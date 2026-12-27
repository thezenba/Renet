#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "renet_steam.h"
#include "renet_config.h"
#include "renet_log.h"
#include "renet_ui.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace renet {

// ============================================================================
// Verified MSVC x86 Steamworks ABI types & callback structs
// ============================================================================

// CRITICAL: User-defined constructor makes this non-trivial so MSVC x86 uses
// hidden sret first-stack-arg return convention matching vagante.exe's CSteamID!
struct SteamID {
    uint64_t raw;
    SteamID() : raw(0) {}
    explicit SteamID(uint64_t v) : raw(v) {}
};
static_assert(sizeof(SteamID) == 8, "SteamID must be 8 bytes");

#pragma pack(push, 8)
struct LobbyCreated_t {
    int32_t m_eResult;
    uint32_t _pad;
    uint64_t m_ulSteamIDLobby;
};
static_assert(sizeof(LobbyCreated_t) == 16, "LobbyCreated_t size");
static_assert(offsetof(LobbyCreated_t, m_ulSteamIDLobby) == 8, "LobbyCreated_t offset");

struct LobbyEnter_t {
    uint64_t m_ulSteamIDLobby;
    uint32_t m_rgfChatPermissions;
    uint32_t m_bLocked; // bool + pad matching vagante.pdb +0x0c -> +0x10
    uint32_t m_EChatRoomEnterResponse;
};
static_assert(sizeof(LobbyEnter_t) == 24, "LobbyEnter_t size");
static_assert(offsetof(LobbyEnter_t, m_EChatRoomEnterResponse) == 16, "LobbyEnter_t offset");

struct LobbyMatchList_t {
    uint32_t m_nLobbiesMatching;
};
static_assert(sizeof(LobbyMatchList_t) == 4, "LobbyMatchList_t size");

struct P2PSessionRequest_t {
    uint64_t m_steamIDRemote;
};
static_assert(sizeof(P2PSessionRequest_t) == 8, "P2PSessionRequest_t size");

struct P2PSessionConnectFail_t {
    uint64_t m_steamIDRemote;
    uint8_t m_eP2PSessionError;
};
static_assert(offsetof(P2PSessionConnectFail_t, m_eP2PSessionError) == 8, "P2PSessionConnectFail_t offset");

struct P2PSessionState_t {
    uint8_t m_bConnectionActive;
    uint8_t m_bConnecting;
    uint8_t m_eP2PSessionError;
    uint8_t m_bUsingRelay;
    int32_t m_nBytesQueuedForSend;
    int32_t m_nPacketsQueuedForSend;
    uint32_t m_nRemoteIP;
    uint16_t m_nRemotePort;
    uint16_t _pad;
};
static_assert(sizeof(P2PSessionState_t) == 20, "P2PSessionState_t size");

struct SteamServersConnected_t {
    uint8_t _unused;
};
static_assert(sizeof(SteamServersConnected_t) == 1, "SteamServersConnected_t size");

struct GSPolicyResponse_t {
    uint8_t m_bSecure;
};
static_assert(sizeof(GSPolicyResponse_t) == 1, "GSPolicyResponse_t size");
#pragma pack(pop)

// Callback IDs verified from vagante.pdb
static constexpr int kCbSteamServersConnected = 101;
static constexpr int kCbGSPolicyResponse      = 115;
static constexpr int kCbLobbyEnter            = 504;
static constexpr int kCbLobbyMatchList        = 510;
static constexpr int kCbLobbyCreated          = 513;
static constexpr int kCbP2PSessionRequest     = 1202;
static constexpr int kCbP2PSessionConnectFail = 1203;

// CCallbackBase layout verified from vagante.exe
struct CCallbackBaseRaw {
    void** vftable;
    uint8_t flags; // bit 1 = registered, bit 2 = gameserver
    uint8_t _pad[3];
    int m_iCallback;
};
static_assert(offsetof(CCallbackBaseRaw, flags) == 4, "flags offset");
static_assert(offsetof(CCallbackBaseRaw, m_iCallback) == 8, "m_iCallback offset");

using PFN_CbRunCallResult = void (__thiscall*)(void* self, void* pvParam, bool bIOFailure, uint64_t hSteamAPICall);
using PFN_CbRunSimple     = void (__thiscall*)(void* self, void* pvParam);
using PFN_CbGetSize       = int  (__thiscall*)(void* self);

// SteamInternal_ContextInit 3-pointer cache struct
struct ContextInitData {
    void (__cdecl* initFn)(void*);
    uintptr_t counter;
    void* iface;
};

// ============================================================================
// Original steam_api.dll function pointers
// ============================================================================
using PFN_SteamAPI_Init                      = bool (__cdecl*)();
using PFN_SteamAPI_Shutdown                  = void (__cdecl*)();
using PFN_SteamAPI_RunCallbacks              = void (__cdecl*)();
using PFN_SteamAPI_GetHSteamUser             = int  (__cdecl*)();
using PFN_SteamAPI_RegisterCallback          = void (__cdecl*)(void*, int);
using PFN_SteamAPI_UnregisterCallback        = void (__cdecl*)(void*);
using PFN_SteamAPI_RegisterCallResult        = void (__cdecl*)(void*, uint64_t);
using PFN_SteamAPI_UnregisterCallResult      = void (__cdecl*)(void*, uint64_t);
using PFN_SteamInternal_ContextInit          = void* (__cdecl*)(void*);
using PFN_SteamInternal_FindUserIface        = void* (__cdecl*)(int, const char*);
using PFN_SteamInternal_FindGameServerIface  = void* (__cdecl*)(int, const char*);
using PFN_SteamInternal_GameServer_Init      = bool (__cdecl*)(uint32_t, uint16_t, uint16_t, uint16_t, int, const char*);
using PFN_SteamGameServer_Shutdown           = void (__cdecl*)();
using PFN_SteamGameServer_RunCallbacks       = void (__cdecl*)();
using PFN_SteamGameServer_GetHSteamUser      = int  (__cdecl*)();

static PFN_SteamAPI_Init                     g_origInit = nullptr;
static PFN_SteamAPI_Shutdown                 g_origShutdown = nullptr;
static PFN_SteamAPI_RunCallbacks             g_origRunCallbacks = nullptr;
static PFN_SteamAPI_GetHSteamUser            g_origGetHSteamUser = nullptr;
static PFN_SteamAPI_RegisterCallback         g_origRegCb = nullptr;
static PFN_SteamAPI_UnregisterCallback       g_origUnregCb = nullptr;
static PFN_SteamAPI_RegisterCallResult       g_origRegCr = nullptr;
static PFN_SteamAPI_UnregisterCallResult     g_origUnregCr = nullptr;
static PFN_SteamInternal_ContextInit         g_origCtxInit = nullptr;
static PFN_SteamInternal_FindUserIface       g_origFindUserIface = nullptr;
static PFN_SteamInternal_FindGameServerIface g_origFindGsIface = nullptr;
static PFN_SteamInternal_GameServer_Init     g_origGsInit = nullptr;
static PFN_SteamGameServer_Shutdown          g_origGsShutdown = nullptr;
static PFN_SteamGameServer_RunCallbacks      g_origGsRunCallbacks = nullptr;
static PFN_SteamGameServer_GetHSteamUser     g_origGsGetHSteamUser = nullptr;

// ============================================================================
// Global Renet state
// ============================================================================
static RenetTransport g_transport;
static std::mutex g_cbMutex;
static bool g_renetBooted = false;
static bool g_steamModeBypass = false;
static bool g_realSteamAvailable = false;
static uintptr_t g_contextCounter = 1;

static uint64_t g_localUserId = 0;
static std::string g_localName = "Vagante";
static uint64_t g_localServerId = 0;
static uint64_t g_localLobbyId = 0;
static uint32_t g_nextSeqId = 1;

static bool g_gsLoggedOn = false;
static bool g_pendingServerConnected = false;
static bool g_lobbyCreatedDispatched = false;
static int g_hostMaxPlayers = 4;
static std::string g_hostServerName = "Renet Server";
static std::map<std::string, std::string> g_hostLobbyData;
static std::vector<std::pair<std::string, std::string>> g_lobbyFilters;
static std::vector<uint64_t> g_lastMatchList;
static uint64_t g_activeClientLobbyId = 0;

struct RegCallback {
    CCallbackBaseRaw* ptr = nullptr;
    int callbackId = 0;
    bool isGameServer = false;
};
struct RegCallResult {
    CCallbackBaseRaw* ptr = nullptr;
    uint64_t handle = 0;
};
struct PendingEvent {
    int callbackId = 0;
    bool isGameServer = false;
    bool isCallResult = false;
    uint64_t handle = 0;
    bool ioFailure = false;
    std::vector<uint8_t> data;
};

static uint64_t g_nextCallHandle = 0x52454E0000000001ULL;
static std::vector<RegCallback> g_callbacks;
static std::vector<RegCallResult> g_callResults;
static std::deque<PendingEvent> g_pendingEvents;

// Deferred main-thread UI/CLI actions
static std::mutex g_actionMutex;
static bool g_pendingHost = false;
static bool g_pendingJoin = false;
static uint64_t g_pendingJoinLobbyId = 0;
static uint64_t g_pendingJoinServerId = 0;
static bool g_pendingDisconnect = false;
static std::atomic<bool> g_forceHostReturn{false};
static bool g_cliActionFired = false;
static uint64_t g_firstDrawMs = 0;

// Helpers to enqueue callbacks & call results
static void enqueueCallback(int cbId, bool isGs, const void* data, size_t size) {
    PendingEvent ev{};
    ev.callbackId = cbId;
    ev.isGameServer = isGs;
    ev.isCallResult = false;
    if (data && size > 0) {
        const auto* p = static_cast<const uint8_t*>(data);
        ev.data.assign(p, p + size);
    }
    std::lock_guard<std::mutex> lk(g_cbMutex);
    g_pendingEvents.push_back(std::move(ev));
}

static uint64_t enqueueCallResult(int cbId, const void* data, size_t size, bool ioFailure = false) {
    uint64_t h = 0;
    PendingEvent ev{};
    ev.callbackId = cbId;
    ev.isCallResult = true;
    ev.ioFailure = ioFailure;
    if (data && size > 0) {
        const auto* p = static_cast<const uint8_t*>(data);
        ev.data.assign(p, p + size);
    }
    {
        std::lock_guard<std::mutex> lk(g_cbMutex);
        h = g_nextCallHandle++;
        ev.handle = h;
        g_pendingEvents.push_back(std::move(ev));
    }
    return h;
}

static void dispatchEvents(bool forGameServer) {
    std::vector<PendingEvent> toRun;
    std::vector<RegCallback> cbs;
    std::vector<RegCallResult> crs;

    {
        std::lock_guard<std::mutex> lk(g_cbMutex);
        auto it = g_pendingEvents.begin();
        while (it != g_pendingEvents.end()) {
            bool match = it->isCallResult ? (!forGameServer) : (it->isGameServer == forGameServer);
            if (match) {
                toRun.push_back(std::move(*it));
                it = g_pendingEvents.erase(it);
            } else {
                ++it;
            }
        }
        if (toRun.empty()) return;
        cbs = g_callbacks;
        crs = g_callResults;
        for (const auto& ev : toRun) {
            if (ev.isCallResult) {
                g_callResults.erase(
                    std::remove_if(g_callResults.begin(), g_callResults.end(),
                                   [&ev](const RegCallResult& r) { return r.handle == ev.handle; }),
                    g_callResults.end());
            }
        }
    }

    for (auto& ev : toRun) {
        void* payload = ev.data.empty() ? nullptr : ev.data.data();
        if (ev.isCallResult) {
            for (const auto& r : crs) {
                if (r.handle == ev.handle && r.ptr && r.ptr->vftable) {
                    auto fn = reinterpret_cast<PFN_CbRunCallResult>(r.ptr->vftable[0]);
                    fn(r.ptr, payload, ev.ioFailure, ev.handle);
                }
            }
            if (ev.callbackId == kCbLobbyCreated) {
                logMsg("Dispatched LobbyCreated_t -> now queuing SteamServersConnected_t + GSPolicyResponse_t");
                std::lock_guard<std::mutex> lk(g_cbMutex);
                g_lobbyCreatedDispatched = true;
                if (g_pendingServerConnected) {
                    g_pendingServerConnected = false;
                    SteamServersConnected_t sc{};
                    PendingEvent e1{};
                    e1.callbackId = kCbSteamServersConnected;
                    e1.isGameServer = true;
                    e1.data.assign(reinterpret_cast<uint8_t*>(&sc), reinterpret_cast<uint8_t*>(&sc) + sizeof(sc));
                    g_pendingEvents.push_back(std::move(e1));

                    GSPolicyResponse_t gp{0};
                    PendingEvent e2{};
                    e2.callbackId = kCbGSPolicyResponse;
                    e2.isGameServer = true;
                    e2.data.assign(reinterpret_cast<uint8_t*>(&gp), reinterpret_cast<uint8_t*>(&gp) + sizeof(gp));
                    g_pendingEvents.push_back(std::move(e2));
                }
            }
        } else {
            for (const auto& c : cbs) {
                if (c.callbackId == ev.callbackId && c.isGameServer == ev.isGameServer && c.ptr && c.ptr->vftable) {
                    auto fn = reinterpret_cast<PFN_CbRunSimple>(c.ptr->vftable[1]);
                    fn(c.ptr, payload);
                }
            }
        }
    }
}

// ============================================================================
// Virtual Steamworks Interfaces (real C++ virtual classes matching vagante.pdb)
// Unique slot-prefixed names prevent MSVC overloaded-method vtable reversal!
// ============================================================================

struct GameIDRaw {
    uint64_t raw;
    GameIDRaw() : raw(0) {}
};
static_assert(sizeof(GameIDRaw) == 8, "GameIDRaw size");

struct SteamIPAddressRaw {
    uint8_t b[20];
};
static_assert(sizeof(SteamIPAddressRaw) == 20, "SteamIPAddressRaw size");

struct DigitalActionRaw {
    uint8_t b[2];
};
static_assert(sizeof(DigitalActionRaw) == 2, "DigitalActionRaw size");

struct AnalogActionRaw {
    uint8_t b[13];
};
static_assert(sizeof(AnalogActionRaw) == 13, "AnalogActionRaw size");

struct MotionDataRaw {
    uint8_t b[40];
};
static_assert(sizeof(MotionDataRaw) == 40, "MotionDataRaw size");

// ---- ISteamNetworking (SteamNetworking006, 22 slots: 0..21) ----
class VirtualSteamNetworking {
public:
    bool isGameServer;
    explicit VirtualSteamNetworking(bool gs) : isGameServer(gs) {}

    virtual bool v00_SendP2PPacket(SteamID remote, const void* pubData, uint32_t cubData, int eSendType, int nChannel) {
        return g_transport.sendP2P(isGameServer, remote.raw, pubData, cubData, eSendType, nChannel);
    }
    virtual bool v01_IsP2PPacketAvailable(uint32_t* pcubMsgSize, int nChannel) {
        return g_transport.isP2PAvailable(isGameServer, pcubMsgSize, nChannel);
    }
    virtual bool v02_ReadP2PPacket(void* pubDest, uint32_t cubDest, uint32_t* pcubMsgSize, SteamID* psteamIDRemote, int nChannel) {
        uint64_t rid = 0;
        bool ok = g_transport.readP2P(isGameServer, pubDest, cubDest, pcubMsgSize, &rid, nChannel);
        if (ok && psteamIDRemote) psteamIDRemote->raw = rid;
        return ok;
    }
    virtual bool v03_AcceptP2PSessionWithUser(SteamID remote) {
        g_transport.acceptP2PSession(isGameServer, remote.raw);
        return true;
    }
    virtual bool v04_CloseP2PSessionWithUser(SteamID remote) {
        return g_transport.closeP2PSession(isGameServer, remote.raw);
    }
    virtual bool v05_CloseP2PChannelWithUser(SteamID, int) { return true; }
    virtual bool v06_GetP2PSessionState(SteamID remote, P2PSessionState_t* out) {
        if (!out) return false;
        memset(out, 0, sizeof(*out));
        bool act = false, conn = false, rel = false;
        uint32_t ip = 0;
        uint16_t port = 0;
        int32_t qb = 0, qp = 0;
        bool ok = g_transport.getP2PSessionState(isGameServer, remote.raw, &act, &conn, &rel, &ip, &port, &qb, &qp);
        out->m_bConnectionActive = act ? 1 : 0;
        out->m_bConnecting = conn ? 1 : 0;
        out->m_eP2PSessionError = 0;
        out->m_bUsingRelay = rel ? 1 : 0;
        out->m_nBytesQueuedForSend = qb;
        out->m_nPacketsQueuedForSend = qp;
        out->m_nRemoteIP = ip;
        out->m_nRemotePort = port;
        return ok;
    }
    virtual bool v07_AllowP2PPacketRelay(bool) { return true; }
    virtual uint32_t v08_CreateListenSocket(int, SteamIPAddressRaw, uint16_t, bool) { return 0; }
    virtual uint32_t v09_CreateP2PConnectionSocket(SteamID, int, int, bool) { return 0; }
    virtual uint32_t v10_CreateConnectionSocket(SteamIPAddressRaw, uint16_t, int) { return 0; }
    virtual bool v11_DestroySocket(uint32_t, bool) { return false; }
    virtual bool v12_DestroyListenSocket(uint32_t, bool) { return false; }
    virtual bool v13_SendDataOnSocket(uint32_t, const void*, uint32_t, bool) { return false; }
    virtual bool v14_IsDataAvailableOnSocket(uint32_t, uint32_t*) { return false; }
    virtual bool v15_RetrieveDataFromSocket(uint32_t, void*, uint32_t, uint32_t*) { return false; }
    virtual bool v16_IsDataAvailable(uint32_t, uint32_t*, uint32_t*) { return false; }
    virtual bool v17_RetrieveData(uint32_t, void*, uint32_t, uint32_t*, uint32_t*) { return false; }
    virtual bool v18_GetSocketInfo(uint32_t, SteamID*, int*, SteamIPAddressRaw*, uint16_t*) { return false; }
    virtual bool v19_GetListenSocketInfo(uint32_t, SteamIPAddressRaw*, uint16_t*) { return false; }
    virtual int v20_GetSocketConnectionType(uint32_t) { return 0; }
    virtual int v21_GetMaxPacketSize(uint32_t) { return 1200; }
};

static VirtualSteamNetworking g_ifaceNetworkingUser(false);
static VirtualSteamNetworking g_ifaceNetworkingGs(true);

// ---- ISteamMatchmaking (SteamMatchMaking009, 38 slots: 0..37) ----
class VirtualSteamMatchmaking {
public:
    virtual int v00_GetFavoriteGameCount() { return 0; }
    virtual bool v01_GetFavoriteGame(int, uint32_t*, uint32_t*, uint16_t*, uint16_t*, uint32_t*, uint32_t*) { return false; }
    virtual int v02_AddFavoriteGame(uint32_t, uint32_t, uint16_t, uint16_t, uint32_t, uint32_t) { return 0; }
    virtual bool v03_RemoveFavoriteGame(uint32_t, uint32_t, uint16_t, uint16_t, uint32_t) { return false; }
    virtual uint64_t v04_RequestLobbyList() {
        auto lobbies = g_transport.getDiscoveredLobbies();
        g_lastMatchList.clear();
        for (const auto& e : lobbies) {
            bool pass = true;
            for (const auto& f : g_lobbyFilters) {
                if (f.first == "gameversion" && !e.gameVersion.empty() && e.gameVersion != f.second) {
                    pass = false;
                    break;
                }
            }
            if (pass) g_lastMatchList.push_back(e.lobbySteamId);
        }
        g_lobbyFilters.clear();
        LobbyMatchList_t res{static_cast<uint32_t>(g_lastMatchList.size())};
        return enqueueCallResult(kCbLobbyMatchList, &res, sizeof(res));
    }
    virtual void v05_AddRequestLobbyListStringFilter(const char* key, const char* val, int) {
        if (key && val) g_lobbyFilters.push_back({key, val});
    }
    virtual void v06_AddRequestLobbyListNumericalFilter(const char*, int, int) {}
    virtual void v07_AddRequestLobbyListNearValueFilter(const char*, int) {}
    virtual void v08_AddRequestLobbyListFilterSlotsAvailable(int) {}
    virtual void v09_AddRequestLobbyListDistanceFilter(int) {}
    virtual void v10_AddRequestLobbyListResultCountFilter(int) {}
    virtual void v11_AddRequestLobbyListCompatibleMembersFilter(SteamID) {}
    virtual SteamID v12_GetLobbyByIndex(int idx) {
        if (idx >= 0 && static_cast<size_t>(idx) < g_lastMatchList.size()) {
            return SteamID(g_lastMatchList[static_cast<size_t>(idx)]);
        }
        return SteamID(0);
    }
    virtual uint64_t v13_CreateLobby(int, int cMaxMembers) {
        g_hostMaxPlayers = cMaxMembers > 0 ? cMaxMembers : 4;
        if (g_localLobbyId == 0) {
            g_localLobbyId = makeLobbySteamId(g_nextSeqId++ + (getConfig().accountId & 0xFFFFu));
        }
        if (g_localServerId == 0) {
            g_localServerId = makeServerSteamId(g_nextSeqId++ + (getConfig().accountId & 0xFFFFu));
        }
        {
            std::lock_guard<std::mutex> lk(g_cbMutex);
            g_lobbyCreatedDispatched = false;
        }
        auto& cfg = getConfig();
        std::string lname = g_hostServerName.empty() ? (g_localName + "'s Game") : g_hostServerName;
        g_transport.updateServerMetadata(g_localLobbyId, g_localServerId, lname, g_hostLobbyData, g_hostMaxPlayers, true);
        g_transport.startHost(cfg.mode, cfg.udpPort, cfg.relayUrl, cfg.projectKey, g_localLobbyId, g_localServerId, lname);

        LobbyCreated_t ev{};
        ev.m_eResult = 1; // k_EResultOK
        ev._pad = 0;
        ev.m_ulSteamIDLobby = g_localLobbyId;
        logMsg("CreateLobby -> lobbySteamId=%llu max=%d", g_localLobbyId, g_hostMaxPlayers);
        return enqueueCallResult(kCbLobbyCreated, &ev, sizeof(ev));
    }
    virtual uint64_t v14_JoinLobby(SteamID lobbyId) {
        g_activeClientLobbyId = lobbyId.raw;
        auto st = g_transport.getStatus();
        if (st.state != TransportState::ClientConnected &&
            st.state != TransportState::Hosting &&
            st.state != TransportState::HostingStarting) {
            for (const auto& e : st.lanLobbies) {
                if (e.lobbySteamId == lobbyId.raw) {
                    char ipPort[96]{};
                    snprintf(ipPort, sizeof(ipPort), "%s:%u", e.ip.c_str(), e.udpPort);
                    logMsg("JoinLobby from native browser -> connecting UDP %s (lobby=%llu)", ipPort, lobbyId.raw);
                    g_transport.connectDirectIp(ipPort, e.udpPort);
                    break;
                }
            }
        }

        LobbyEnter_t ev{};
        ev.m_ulSteamIDLobby = lobbyId.raw;
        ev.m_rgfChatPermissions = 0;
        ev.m_bLocked = 0;
        ev.m_EChatRoomEnterResponse = 1; // k_EChatRoomEnterResponseSuccess
        logMsg("JoinLobby -> lobbySteamId=%llu (success)", lobbyId.raw);
        return enqueueCallResult(kCbLobbyEnter, &ev, sizeof(ev));
    }
    virtual void v15_LeaveLobby(SteamID lobbyId) {
        logMsg("LeaveLobby %llu", lobbyId.raw);
        if (lobbyId.raw == g_localLobbyId && g_localLobbyId != 0) {
            g_transport.clearServerMetadata();
            g_transport.stopHost();
            g_localLobbyId = 0;
        } else if (lobbyId.raw == g_activeClientLobbyId) {
            g_transport.disconnectClient();
            g_activeClientLobbyId = 0;
        }
    }
    virtual bool v16_InviteUserToLobby(SteamID, SteamID) { return true; }
    virtual int v17_GetNumLobbyMembers(SteamID lobbyId) {
        return static_cast<int>(g_transport.getLobbyMembers(lobbyId.raw).size());
    }
    virtual SteamID v18_GetLobbyMemberByIndex(SteamID lobbyId, int idx) {
        auto m = g_transport.getLobbyMembers(lobbyId.raw);
        if (idx >= 0 && static_cast<size_t>(idx) < m.size()) return SteamID(m[static_cast<size_t>(idx)]);
        return SteamID(0);
    }
    virtual const char* v19_GetLobbyData(SteamID lobbyId, const char* key) {
        static thread_local std::string tlsBuf;
        if (!key) return "";
        tlsBuf = g_transport.getLobbyData(lobbyId.raw, key);
        return tlsBuf.c_str();
    }
    virtual bool v20_SetLobbyData(SteamID lobbyId, const char* key, const char* val) {
        if (!key || !val) return false;
        g_hostLobbyData[key] = val;
        if (strcmp(key, "lobbyname") == 0) g_hostServerName = val;
        bool joinable = true;
        auto it = g_hostLobbyData.find("joinable");
        if (it != g_hostLobbyData.end() && it->second == "0") joinable = false;
        g_transport.updateServerMetadata(lobbyId.raw ? lobbyId.raw : g_localLobbyId, g_localServerId,
                                         g_hostServerName, g_hostLobbyData, g_hostMaxPlayers, joinable);
        return true;
    }
    virtual int v21_GetLobbyDataCount(SteamID lobbyId) {
        return static_cast<int>(g_transport.getAllLobbyData(lobbyId.raw).size());
    }
    virtual bool v22_GetLobbyDataByIndex(SteamID lobbyId, int idx, char* keyBuf, int keySz, char* valBuf, int valSz) {
        auto all = g_transport.getAllLobbyData(lobbyId.raw);
        if (idx < 0 || static_cast<size_t>(idx) >= all.size()) return false;
        if (keyBuf && keySz > 0) strncpy_s(keyBuf, static_cast<size_t>(keySz), all[static_cast<size_t>(idx)].first.c_str(), _TRUNCATE);
        if (valBuf && valSz > 0) strncpy_s(valBuf, static_cast<size_t>(valSz), all[static_cast<size_t>(idx)].second.c_str(), _TRUNCATE);
        return true;
    }
    virtual bool v23_DeleteLobbyData(SteamID, const char* key) {
        if (!key) return false;
        g_hostLobbyData.erase(key);
        return true;
    }
    virtual const char* v24_GetLobbyMemberData(SteamID, SteamID, const char*) { return ""; }
    virtual void v25_SetLobbyMemberData(SteamID, const char*, const char*) {}
    virtual bool v26_SendLobbyChatMsg(SteamID, const void*, int) { return true; }
    virtual int v27_GetLobbyChatEntry(SteamID, int, SteamID*, void*, int, int*) { return 0; }
    virtual bool v28_RequestLobbyData(SteamID) { return true; }
    virtual void v29_SetLobbyGameServer(SteamID lobbyId, uint32_t, uint16_t, SteamID serverId) {
        g_localServerId = serverId.raw;
        g_transport.updateServerMetadata(lobbyId.raw, g_localServerId, g_hostServerName, g_hostLobbyData, g_hostMaxPlayers, true);
        logMsg("SetLobbyGameServer lobby=%llu server=%llu", lobbyId.raw, serverId.raw);
    }
    virtual bool v30_GetLobbyGameServer(SteamID lobbyId, uint32_t* outIp, uint16_t* outPort, SteamID* outServerId) {
        uint64_t sid = 0;
        if (!g_transport.getLobbyGameServer(lobbyId.raw, &sid)) return false;
        if (outIp) *outIp = 0;
        if (outPort) *outPort = 0;
        if (outServerId) outServerId->raw = sid;
        return true;
    }
    virtual bool v31_SetLobbyMemberLimit(SteamID, int limit) {
        g_hostMaxPlayers = limit > 0 ? limit : 4;
        return true;
    }
    virtual int v32_GetLobbyMemberLimit(SteamID) { return g_hostMaxPlayers; }
    virtual bool v33_SetLobbyType(SteamID, int) { return true; }
    virtual bool v34_SetLobbyJoinable(SteamID lobbyId, bool joinable) {
        g_hostLobbyData["joinable"] = joinable ? "1" : "0";
        g_transport.updateServerMetadata(lobbyId.raw, g_localServerId, g_hostServerName, g_hostLobbyData, g_hostMaxPlayers, joinable);
        return true;
    }
    virtual SteamID v35_GetLobbyOwner(SteamID lobbyId) {
        return SteamID(g_transport.getLobbyOwner(lobbyId.raw));
    }
    virtual bool v36_SetLobbyOwner(SteamID, SteamID) { return true; }
    virtual bool v37_SetLinkedLobby(SteamID, SteamID) { return true; }
};

static VirtualSteamMatchmaking g_ifaceMatchmaking;

// ---- ISteamGameServer (SteamGameServer013, 44 slots: 0..43) ----
class VirtualSteamGameServer {
public:
    virtual bool v00_InitGameServer(uint32_t, uint16_t, uint16_t, uint32_t, uint32_t, const char*) { return true; }
    virtual void v01_SetProduct(const char*) {}
    virtual void v02_SetGameDescription(const char*) {}
    virtual void v03_SetModDir(const char*) {}
    virtual void v04_SetDedicatedServer(bool) {}
    virtual void v05_LogOn(const char*) {}
    virtual void v06_LogOnAnonymous() {
        g_gsLoggedOn = true;
        logMsg("SteamGameServer::LogOnAnonymous (serverId=%llu)", g_localServerId);
        std::lock_guard<std::mutex> lk(g_cbMutex);
        if (g_lobbyCreatedDispatched) {
            SteamServersConnected_t sc{};
            PendingEvent e1{};
            e1.callbackId = kCbSteamServersConnected;
            e1.isGameServer = true;
            e1.data.assign(reinterpret_cast<uint8_t*>(&sc), reinterpret_cast<uint8_t*>(&sc) + sizeof(sc));
            g_pendingEvents.push_back(std::move(e1));

            GSPolicyResponse_t gp{0};
            PendingEvent e2{};
            e2.callbackId = kCbGSPolicyResponse;
            e2.isGameServer = true;
            e2.data.assign(reinterpret_cast<uint8_t*>(&gp), reinterpret_cast<uint8_t*>(&gp) + sizeof(gp));
            g_pendingEvents.push_back(std::move(e2));
        } else {
            // Wait until LobbyCreated_t finishes dispatching so server->steamIDLobby is set!
            g_pendingServerConnected = true;
        }
    }
    virtual void v07_LogOff() { g_gsLoggedOn = false; }
    virtual bool v08_BLoggedOn() { return g_gsLoggedOn; }
    virtual bool v09_BSecure() { return false; }
    virtual SteamID v10_GetSteamID() { return SteamID(g_localServerId); }
    virtual bool v11_WasRestartRequested() { return false; }
    virtual void v12_SetMaxPlayerCount(int c) { if (c > 0) g_hostMaxPlayers = c; }
    virtual void v13_SetBotPlayerCount(int) {}
    virtual void v14_SetServerName(const char* name) { if (name && name[0]) g_hostServerName = name; }
    virtual void v15_SetMapName(const char*) {}
    virtual void v16_SetPasswordProtected(bool) {}
    virtual void v17_SetSpectatorPort(uint16_t) {}
    virtual void v18_SetSpectatorServerName(const char*) {}
    virtual void v19_ClearAllKeyValues() {}
    virtual void v20_SetKeyValue(const char*, const char*) {}
    virtual void v21_SetGameTags(const char*) {}
    virtual void v22_SetGameData(const char*) {}
    virtual void v23_SetRegion(const char*) {}
    virtual bool v24_SendUserConnectAndAuthenticate(uint32_t, const void*, uint32_t, SteamID*) { return false; }
    virtual SteamID v25_CreateUnauthenticatedUserConnection() { return SteamID(0); }
    virtual void v26_SendUserDisconnect(SteamID) {}
    virtual bool v27_BUpdateUserData(SteamID, const char*, uint32_t) { return false; }
    virtual uint32_t v28_GetAuthSessionTicket(void*, int, uint32_t*) { return 0; }
    virtual int v29_BeginAuthSession(const void*, int, SteamID) { return 0; /* k_EBeginAuthSessionResultOK */ }
    virtual void v30_EndAuthSession(SteamID) {}
    virtual void v31_CancelAuthTicket(uint32_t) {}
    virtual int v32_UserHasLicenseForApp(SteamID, uint32_t) { return 0; }
    virtual bool v33_RequestUserGroupStatus(SteamID, SteamID) { return false; }
    virtual void v34_GetGameplayStats() {}
    virtual uint64_t v35_GetServerReputation() { return 0; }
    virtual SteamIPAddressRaw v36_GetPublicIP() { return SteamIPAddressRaw{}; }
    virtual bool v37_HandleIncomingPacket(const void*, int, uint32_t, uint16_t) { return false; }
    virtual int v38_GetNextOutgoingPacket(void*, int, uint32_t*, uint16_t*) { return 0; }
    virtual void v39_EnableHeartbeats(bool) {}
    virtual void v40_SetHeartbeatInterval(int) {}
    virtual void v41_ForceHeartbeat() {}
    virtual uint64_t v42_AssociateWithClan(SteamID) { return 0; }
    virtual uint64_t v43_ComputeNewPlayerCompatibility(SteamID) { return 0; }
};

static VirtualSteamGameServer g_ifaceGameServer;

// ---- ISteamUser (SteamUser020, 31 slots: 0..30) ----
class VirtualSteamUser {
public:
    virtual int v00_GetHSteamUser() { return 1; }
    virtual bool v01_BLoggedOn() { return true; }
    virtual SteamID v02_GetSteamID() { return SteamID(g_localUserId); }
    virtual int v03_InitiateGameConnection(void*, int, SteamID, uint32_t, uint16_t, bool) { return 0; }
    virtual void v04_TerminateGameConnection(uint32_t, uint16_t) {}
    virtual void v05_TrackAppUsageEvent(GameIDRaw, int, const char*) {}
    virtual bool v06_GetUserDataFolder(char*, int) { return false; }
    virtual void v07_StartVoiceRecording() {}
    virtual void v08_StopVoiceRecording() {}
    virtual int v09_GetAvailableVoice(uint32_t*, uint32_t*, uint32_t) { return 0; }
    virtual int v10_GetVoice(bool, void*, uint32_t, uint32_t*, bool, void*, uint32_t, uint32_t*, uint32_t) { return 0; }
    virtual int v11_DecompressVoice(const void*, uint32_t, void*, uint32_t, uint32_t*, uint32_t) { return 0; }
    virtual uint32_t v12_GetVoiceOptimalSampleRate() { return 0; }
    virtual uint32_t v13_GetAuthSessionTicket(void* pTicket, int cbMax, uint32_t* pcbTicket) {
        if (pTicket && cbMax >= 4) {
            uint32_t tok = 0x52454E54u;
            memcpy(pTicket, &tok, 4);
            if (pcbTicket) *pcbTicket = 4;
        } else if (pcbTicket) {
            *pcbTicket = 0;
        }
        return 1;
    }
    virtual int v14_BeginAuthSession(const void*, int, SteamID) { return 0; }
    virtual void v15_EndAuthSession(SteamID) {}
    virtual void v16_CancelAuthTicket(uint32_t) {}
    virtual int v17_UserHasLicenseForApp(SteamID, uint32_t) { return 0; }
    virtual bool v18_BIsBehindNAT() { return false; }
    virtual void v19_AdvertiseGame(SteamID, uint32_t, uint16_t) {}
    virtual uint64_t v20_RequestEncryptedAppTicket(void*, int) { return 0; }
    virtual bool v21_GetEncryptedAppTicket(void*, int, uint32_t*) { return false; }
    virtual int v22_GetGameBadgeLevel(int, bool) { return 0; }
    virtual int v23_GetPlayerSteamLevel() { return 0; }
    virtual uint64_t v24_RequestStoreAuthURL(const char*) { return 0; }
    virtual bool v25_BIsPhoneVerified() { return false; }
    virtual bool v26_BIsTwoFactorEnabled() { return false; }
    virtual bool v27_BIsPhoneIdentifying() { return false; }
    virtual bool v28_BIsPhoneRequiringVerification() { return false; }
    virtual uint64_t v29_GetMarketEligibility() { return 0; }
    virtual uint64_t v30_GetDurationControl() { return 0; }
};

static VirtualSteamUser g_ifaceUser;

// ---- ISteamFriends (SteamFriends017, 74 slots: 0..73) ----
class VirtualSteamFriends {
public:
    virtual const char* v00_GetPersonaName() { return g_localName.c_str(); }
    virtual uint64_t v01_SetPersonaName(const char*) { return 0; }
    virtual int v02_GetPersonaState() { return 1; /* k_EPersonaStateOnline */ }
    virtual int v03_GetFriendCount(int) { return 0; }
    virtual SteamID v04_GetFriendByIndex(int, int) { return SteamID(0); }
    virtual int v05_GetFriendRelationship(SteamID) { return 0; }
    virtual int v06_GetFriendPersonaState(SteamID) { return 1; }
    virtual const char* v07_GetFriendPersonaName(SteamID id) {
        static thread_local std::string tlsName;
        if (id.raw == g_localUserId) return g_localName.c_str();
        tlsName = g_transport.getPeerName(id.raw);
        return tlsName.c_str();
    }
    virtual bool v08_GetFriendGamePlayed(SteamID, void*) { return false; }
    virtual const char* v09_GetFriendPersonaNameHistory(SteamID, int) { return ""; }
    virtual int v10_GetFriendSteamLevel(SteamID) { return 0; }
    virtual const char* v11_GetPlayerNickname(SteamID) { return ""; }
    virtual int v12_GetFriendsGroupCount() { return 0; }
    virtual int16_t v13_GetFriendsGroupIDByIndex(int) { return -1; }
    virtual const char* v14_GetFriendsGroupName(int16_t) { return ""; }
    virtual int v15_GetFriendsGroupMembersCount(int16_t) { return 0; }
    virtual void v16_GetFriendsGroupMembersList(int16_t, SteamID*, int) {}
    virtual bool v17_HasFriend(SteamID, int) { return false; }
    virtual int v18_GetClanCount() { return 0; }
    virtual SteamID v19_GetClanByIndex(int) { return SteamID(0); }
    virtual const char* v20_GetClanName(SteamID) { return ""; }
    virtual const char* v21_GetClanTag(SteamID) { return ""; }
    virtual bool v22_GetClanActivityCounts(SteamID, int*, int*, int*) { return false; }
    virtual uint64_t v23_DownloadClanActivityCounts(SteamID*, int) { return 0; }
    virtual int v24_GetFriendCountFromSource(SteamID) { return 0; }
    virtual SteamID v25_GetFriendFromSourceByIndex(SteamID, int) { return SteamID(0); }
    virtual bool v26_IsUserInSource(SteamID, SteamID) { return false; }
    virtual void v27_SetInGameVoiceSpeaking(SteamID, bool) {}
    virtual void v28_ActivateGameOverlay(const char*) {}
    virtual void v29_ActivateGameOverlayToUser(const char*, SteamID) {}
    virtual void v30_ActivateGameOverlayToWebPage(const char*, int) {}
    virtual void v31_ActivateGameOverlayToStore(uint32_t, int) {}
    virtual void v32_SetPlayedWith(SteamID) {}
    virtual void v33_ActivateGameOverlayInviteDialog(SteamID) {}
    virtual int v34_GetSmallFriendAvatar(SteamID) { return 0; }
    virtual int v35_GetMediumFriendAvatar(SteamID) { return 0; }
    virtual int v36_GetLargeFriendAvatar(SteamID) { return 0; }
    virtual bool v37_RequestUserInformation(SteamID, bool) { return false; }
    virtual uint64_t v38_RequestClanOfficerList(SteamID) { return 0; }
    virtual SteamID v39_GetClanOwner(SteamID) { return SteamID(0); }
    virtual int v40_GetClanOfficerCount(SteamID) { return 0; }
    virtual SteamID v41_GetClanOfficerByIndex(SteamID, int) { return SteamID(0); }
    virtual uint32_t v42_GetUserRestrictions() { return 0; }
    virtual bool v43_SetRichPresence(const char*, const char*) { return true; }
    virtual void v44_ClearRichPresence() {}
    virtual const char* v45_GetFriendRichPresence(SteamID, const char*) { return ""; }
    virtual int v46_GetFriendRichPresenceKeyCount(SteamID) { return 0; }
    virtual const char* v47_GetFriendRichPresenceKeyByIndex(SteamID, int) { return ""; }
    virtual void v48_RequestFriendRichPresence(SteamID) {}
    virtual bool v49_InviteUserToGame(SteamID, const char*) { return false; }
    virtual int v50_GetCoplayFriendCount() { return 0; }
    virtual SteamID v51_GetCoplayFriend(int) { return SteamID(0); }
    virtual int v52_GetFriendCoplayTime(SteamID) { return 0; }
    virtual uint32_t v53_GetFriendCoplayGame(SteamID) { return 0; }
    virtual uint64_t v54_JoinClanChatRoom(SteamID) { return 0; }
    virtual bool v55_LeaveClanChatRoom(SteamID) { return false; }
    virtual int v56_GetClanChatMemberCount(SteamID) { return 0; }
    virtual SteamID v57_GetChatMemberByIndex(SteamID, int) { return SteamID(0); }
    virtual bool v58_SendClanChatMessage(SteamID, const char*) { return false; }
    virtual int v59_GetClanChatMessage(SteamID, int, void*, int, int*, SteamID*) { return 0; }
    virtual bool v60_IsClanChatAdmin(SteamID, SteamID) { return false; }
    virtual bool v61_IsClanChatWindowOpenInSteam(SteamID) { return false; }
    virtual bool v62_OpenClanChatWindowInSteam(SteamID) { return false; }
    virtual bool v63_CloseClanChatWindowInSteam(SteamID) { return false; }
    virtual bool v64_SetListenForFriendsMessages(bool) { return false; }
    virtual bool v65_ReplyToFriendMessage(SteamID, const char*) { return false; }
    virtual int v66_GetFriendMessage(SteamID, int, void*, int, int*) { return 0; }
    virtual uint64_t v67_GetFollowerCount(SteamID) { return 0; }
    virtual uint64_t v68_IsFollowing(SteamID) { return 0; }
    virtual uint64_t v69_EnumerateFollowingList(uint32_t) { return 0; }
    virtual bool v70_IsClanPublic(SteamID) { return false; }
    virtual bool v71_IsClanOfficialGameGroup(SteamID) { return false; }
    virtual int v72_GetNumChatsWithUnreadPriorityMessages() { return 0; }
    virtual void v73_ActivateGameOverlayRemotePlayTogetherInviteDialog(SteamID) {}
};

static VirtualSteamFriends g_ifaceFriends;

// ---- ISteamUtils (SteamUtils009, 34 slots: 0..33) ----
class VirtualSteamUtils {
public:
    virtual uint32_t v00_GetSecondsSinceAppActive() { return 0; }
    virtual uint32_t v01_GetSecondsSinceComputerActive() { return 0; }
    virtual int v02_GetConnectedUniverse() { return 1; }
    virtual uint32_t v03_GetServerRealTime() { return 0; }
    virtual const char* v04_GetIPCountry() { return "BR"; }
    virtual bool v05_GetImageSize(int, uint32_t* w, uint32_t* h) {
        if (w) *w = 0;
        if (h) *h = 0;
        return false;
    }
    virtual bool v06_GetImageRGBA(int, uint8_t*, int) { return false; }
    virtual bool v07_GetCSERIPPort(uint32_t*, uint16_t*) { return false; }
    virtual uint8_t v08_GetCurrentBatteryPower() { return 255; }
    virtual uint32_t v09_GetAppID() { return 323220u; }
    virtual void v10_SetOverlayNotificationPosition(int) {}
    virtual bool v11_IsAPICallCompleted(uint64_t, bool*) { return false; }
    virtual int v12_GetAPICallFailureReason(uint64_t) { return 0; }
    virtual bool v13_GetAPICallResult(uint64_t, void*, int, int, bool*) { return false; }
    virtual void v14_RunFrame() {}
    virtual uint32_t v15_GetIPCCallCount() { return 0; }
    virtual void v16_SetWarningMessageHook(void*) {}
    virtual bool v17_IsOverlayEnabled() { return false; }
    virtual bool v18_BOverlayNeedsPresent() { return false; }
    virtual uint64_t v19_CheckFileSignature(const char*) { return 0; }
    virtual bool v20_ShowGamepadTextInput(int, int, const char*, uint32_t, const char*) { return false; }
    virtual uint32_t v21_GetEnteredGamepadTextLength() { return 0; }
    virtual bool v22_GetEnteredGamepadTextInput(char*, uint32_t) { return false; }
    virtual const char* v23_GetSteamUILanguage() { return "english"; }
    virtual bool v24_IsSteamRunningInVR() { return false; }
    virtual void v25_SetOverlayNotificationInset(int, int) {}
    virtual bool v26_IsSteamInBigPictureMode() { return false; }
    virtual void v27_StartVRDashboard() {}
    virtual bool v28_IsVRHeadsetStreamingEnabled() { return false; }
    virtual void v29_SetVRHeadsetStreamingEnabled(bool) {}
    virtual bool v30_IsSteamChinaLauncher() { return false; }
    virtual bool v31_InitFilterText() { return false; }
    virtual int v32_FilterText(char*, uint32_t, const char*, bool) { return 0; }
    virtual int v33_GetIPv6ConnectivityState(int) { return 0; }
};

static VirtualSteamUtils g_ifaceUtils;

// ---- Offline typed stubs matching vagante.pdb exactly ----

// ISteamUserStats (STEAMUSERSTATS_INTERFACE_VERSION011, 43 slots: 0..42)
class StubSteamUserStats {
public:
    virtual bool v00_RequestCurrentStats() { return false; }
    virtual bool v01_GetStatFloat(const char*, float*) { return false; }
    virtual bool v02_GetStatInt(const char*, int*) { return false; }
    virtual bool v03_SetStatFloat(const char*, float) { return false; }
    virtual bool v04_SetStatInt(const char*, int) { return false; }
    virtual bool v05_UpdateAvgRateStat(const char*, float, double) { return false; }
    virtual bool v06_GetAchievement(const char*, bool*) { return false; }
    virtual bool v07_SetAchievement(const char*) { return false; }
    virtual bool v08_ClearAchievement(const char*) { return false; }
    virtual bool v09_GetAchievementAndUnlockTime(const char*, bool*, uint32_t*) { return false; }
    virtual bool v10_StoreStats() { return false; }
    virtual int v11_GetAchievementIcon(const char*) { return 0; }
    virtual const char* v12_GetAchievementDisplayAttribute(const char*, const char*) { return ""; }
    virtual bool v13_IndicateAchievementProgress(const char*, uint32_t, uint32_t) { return false; }
    virtual uint32_t v14_GetNumAchievements() { return 0; }
    virtual const char* v15_GetAchievementName(uint32_t) { return ""; }
    virtual uint64_t v16_RequestUserStats(SteamID) { return 0; }
    virtual bool v17_GetUserStatFloat(SteamID, const char*, float*) { return false; }
    virtual bool v18_GetUserStatInt(SteamID, const char*, int*) { return false; }
    virtual bool v19_GetUserAchievement(SteamID, const char*, bool*) { return false; }
    virtual bool v20_GetUserAchievementAndUnlockTime(SteamID, const char*, bool*, uint32_t*) { return false; }
    virtual bool v21_ResetAllStats(bool) { return false; }
    virtual uint64_t v22_FindOrCreateLeaderboard(const char*, int, int) { return 0; }
    virtual uint64_t v23_FindLeaderboard(const char*) { return 0; }
    virtual const char* v24_GetLeaderboardName(uint64_t) { return ""; }
    virtual int v25_GetLeaderboardEntryCount(uint64_t) { return 0; }
    virtual int v26_GetLeaderboardSortMethod(uint64_t) { return 0; }
    virtual int v27_GetLeaderboardDisplayType(uint64_t) { return 0; }
    virtual uint64_t v28_DownloadLeaderboardEntries(uint64_t, int, int, int) { return 0; }
    virtual uint64_t v29_DownloadLeaderboardEntriesForUsers(uint64_t, SteamID*, int) { return 0; }
    virtual bool v30_GetDownloadedLeaderboardEntry(uint64_t, int, void*, int*, int) { return false; }
    virtual uint64_t v31_UploadLeaderboardScore(uint64_t, int, int, const int*, int) { return 0; }
    virtual uint64_t v32_AttachLeaderboardUGC(uint64_t, uint64_t) { return 0; }
    virtual uint64_t v33_GetNumberOfCurrentPlayers() { return 0; }
    virtual uint64_t v34_RequestGlobalAchievementPercentages() { return 0; }
    virtual int v35_GetMostAchievedAchievementInfo(char*, uint32_t, float*, bool*) { return -1; }
    virtual int v36_GetNextMostAchievedAchievementInfo(int, char*, uint32_t, float*, bool*) { return -1; }
    virtual bool v37_GetAchievementAchievedPercent(const char*, float*) { return false; }
    virtual uint64_t v38_RequestGlobalStats(int) { return 0; }
    virtual bool v39_GetGlobalStatDouble(const char*, double*) { return false; }
    virtual bool v40_GetGlobalStatInt64(const char*, int64_t*) { return false; }
    virtual int v41_GetGlobalStatHistoryDouble(const char*, double*, uint32_t) { return 0; }
    virtual int v42_GetGlobalStatHistoryInt64(const char*, int64_t*, uint32_t) { return 0; }
};

// ISteamController (SteamController007, 34 slots: 0..33)
class StubSteamController {
public:
    virtual bool v00_Init() { return false; }
    virtual bool v01_Shutdown() { return true; }
    virtual void v02_RunFrame() {}
    virtual int v03_GetConnectedControllers(uint64_t*) { return 0; }
    virtual uint64_t v04_GetActionSetHandle(const char*) { return 0; }
    virtual void v05_ActivateActionSet(uint64_t, uint64_t) {}
    virtual uint64_t v06_GetCurrentActionSet(uint64_t) { return 0; }
    virtual void v07_ActivateActionSetLayer(uint64_t, uint64_t) {}
    virtual void v08_DeactivateActionSetLayer(uint64_t, uint64_t) {}
    virtual void v09_DeactivateAllActionSetLayers(uint64_t) {}
    virtual int v10_GetActiveActionSetLayers(uint64_t, uint64_t*) { return 0; }
    virtual uint64_t v11_GetDigitalActionHandle(const char*) { return 0; }
    virtual DigitalActionRaw v12_GetDigitalActionData(uint64_t, uint64_t) { return DigitalActionRaw{}; }
    virtual int v13_GetDigitalActionOrigins(uint64_t, uint64_t, uint64_t, int*) { return 0; }
    virtual uint64_t v14_GetAnalogActionHandle(const char*) { return 0; }
    virtual AnalogActionRaw v15_GetAnalogActionData(uint64_t, uint64_t) { return AnalogActionRaw{}; }
    virtual int v16_GetAnalogActionOrigins(uint64_t, uint64_t, uint64_t, int*) { return 0; }
    virtual const char* v17_GetGlyphForActionOrigin(int) { return ""; }
    virtual const char* v18_GetStringForActionOrigin(int) { return ""; }
    virtual void v19_StopAnalogActionMomentum(uint64_t, uint64_t) {}
    virtual MotionDataRaw v20_GetMotionData(uint64_t) { return MotionDataRaw{}; }
    virtual void v21_TriggerHapticPulse(uint64_t, int, uint16_t) {}
    virtual void v22_TriggerRepeatedHapticPulse(uint64_t, int, uint16_t, uint16_t, uint16_t, uint32_t) {}
    virtual void v23_TriggerVibration(uint64_t, uint16_t, uint16_t) {}
    virtual void v24_SetLEDColor(uint64_t, uint8_t, uint8_t, uint8_t, uint32_t) {}
    virtual bool v25_ShowBindingPanel(uint64_t) { return false; }
    virtual int v26_GetInputTypeForHandle(uint64_t) { return 0; }
    virtual uint64_t v27_GetControllerForGamepadIndex(int) { return 0; }
    virtual int v28_GetGamepadIndexForController(uint64_t) { return -1; }
    virtual const char* v29_GetStringForXboxOrigin(int) { return ""; }
    virtual const char* v30_GetGlyphForXboxOrigin(int) { return ""; }
    virtual int v31_GetActionOriginFromXboxOrigin(uint64_t, int) { return 0; }
    virtual int v32_TranslateActionOrigin(int, int) { return 0; }
    virtual bool v33_GetControllerBindingRevision(uint64_t, int*, int*) { return false; }
};

// ISteamUGC (STEAMUGC_INTERFACE_VERSION014, 79 slots: 0..78)
class StubSteamUGC {
public:
    virtual uint64_t v00_CreateQueryUserUGCRequest(uint32_t, int, int, int, uint32_t, uint32_t, uint32_t) { return 0; }
    virtual uint64_t v01_CreateQueryAllUGCRequestStr(int, int, uint32_t, uint32_t, const char*) { return 0; }
    virtual uint64_t v02_CreateQueryAllUGCRequestU32(int, int, uint32_t, uint32_t, uint32_t) { return 0; }
    virtual uint64_t v03_CreateQueryUGCDetailsRequest(uint64_t*, uint32_t) { return 0; }
    virtual uint64_t v04_SendQueryUGCRequest(uint64_t) { return 0; }
    virtual bool v05_GetQueryUGCResult(uint64_t, uint32_t, void*) { return false; }
    virtual bool v06_GetQueryUGCPreviewURL(uint64_t, uint32_t, char*, uint32_t) { return false; }
    virtual bool v07_GetQueryUGCMetadata(uint64_t, uint32_t, char*, uint32_t) { return false; }
    virtual bool v08_GetQueryUGCChildren(uint64_t, uint32_t, uint64_t*, uint32_t) { return false; }
    virtual bool v09_GetQueryUGCStatistic(uint64_t, uint32_t, int, uint64_t*) { return false; }
    virtual uint32_t v10_GetQueryUGCNumAdditionalPreviews(uint64_t, uint32_t) { return 0; }
    virtual bool v11_GetQueryUGCAdditionalPreview(uint64_t, uint32_t, uint32_t, char*, uint32_t, char*, uint32_t, int*) { return false; }
    virtual uint32_t v12_GetQueryUGCNumKeyValueTags(uint64_t, uint32_t) { return 0; }
    virtual bool v13_GetQueryUGCKeyValueTagKey(uint64_t, uint32_t, const char*, char*, uint32_t) { return false; }
    virtual bool v14_GetQueryUGCKeyValueTagIdx(uint64_t, uint32_t, uint32_t, char*, uint32_t, char*, uint32_t) { return false; }
    virtual bool v15_ReleaseQueryUGCRequest(uint64_t) { return false; }
    virtual bool v16_AddRequiredTag(uint64_t, const char*) { return false; }
    virtual bool v17_AddRequiredTagGroup(uint64_t, const void*) { return false; }
    virtual bool v18_AddExcludedTag(uint64_t, const char*) { return false; }
    virtual bool v19_SetReturnOnlyIDs(uint64_t, bool) { return false; }
    virtual bool v20_SetReturnKeyValueTags(uint64_t, bool) { return false; }
    virtual bool v21_SetReturnLongDescription(uint64_t, bool) { return false; }
    virtual bool v22_SetReturnMetadata(uint64_t, bool) { return false; }
    virtual bool v23_SetReturnChildren(uint64_t, bool) { return false; }
    virtual bool v24_SetReturnAdditionalPreviews(uint64_t, bool) { return false; }
    virtual bool v25_SetReturnTotalOnly(uint64_t, bool) { return false; }
    virtual bool v26_SetReturnPlaytimeStats(uint64_t, uint32_t) { return false; }
    virtual bool v27_SetLanguage(uint64_t, const char*) { return false; }
    virtual bool v28_SetAllowCachedResponse(uint64_t, uint32_t) { return false; }
    virtual bool v29_SetCloudFileNameFilter(uint64_t, const char*) { return false; }
    virtual bool v30_SetMatchAnyTag(uint64_t, bool) { return false; }
    virtual bool v31_SetSearchText(uint64_t, const char*) { return false; }
    virtual bool v32_SetRankedByTrendDays(uint64_t, uint32_t) { return false; }
    virtual bool v33_AddRequiredKeyValueTag(uint64_t, const char*, const char*) { return false; }
    virtual uint64_t v34_RequestUGCDetails(uint64_t, uint32_t) { return 0; }
    virtual uint64_t v35_CreateItem(uint32_t, int) { return 0; }
    virtual uint64_t v36_StartItemUpdate(uint32_t, uint64_t) { return 0; }
    virtual bool v37_SetItemTitle(uint64_t, const char*) { return false; }
    virtual bool v38_SetItemDescription(uint64_t, const char*) { return false; }
    virtual bool v39_SetItemUpdateLanguage(uint64_t, const char*) { return false; }
    virtual bool v40_SetItemMetadata(uint64_t, const char*) { return false; }
    virtual bool v41_SetItemVisibility(uint64_t, int) { return false; }
    virtual bool v42_SetItemTags(uint64_t, const void*) { return false; }
    virtual bool v43_SetItemContent(uint64_t, const char*) { return false; }
    virtual bool v44_SetItemPreview(uint64_t, const char*) { return false; }
    virtual bool v45_SetAllowLegacyUpload(uint64_t, bool) { return false; }
    virtual bool v46_RemoveAllItemKeyValueTags(uint64_t) { return false; }
    virtual bool v47_RemoveItemKeyValueTags(uint64_t, const char*) { return false; }
    virtual bool v48_AddItemKeyValueTag(uint64_t, const char*, const char*) { return false; }
    virtual bool v49_AddItemPreviewFile(uint64_t, const char*, int) { return false; }
    virtual bool v50_AddItemPreviewVideo(uint64_t, const char*) { return false; }
    virtual bool v51_UpdateItemPreviewFile(uint64_t, uint32_t, const char*) { return false; }
    virtual bool v52_UpdateItemPreviewVideo(uint64_t, uint32_t, const char*) { return false; }
    virtual bool v53_RemoveItemPreview(uint64_t, uint32_t) { return false; }
    virtual uint64_t v54_SubmitItemUpdate(uint64_t, const char*) { return 0; }
    virtual int v55_GetItemUpdateProgress(uint64_t, uint64_t*, uint64_t*) { return 0; }
    virtual uint64_t v56_SetUserItemVote(uint64_t, bool) { return 0; }
    virtual uint64_t v57_GetUserItemVote(uint64_t) { return 0; }
    virtual uint64_t v58_AddItemToFavorites(uint32_t, uint64_t) { return 0; }
    virtual uint64_t v59_RemoveItemFromFavorites(uint32_t, uint64_t) { return 0; }
    virtual uint64_t v60_SubscribeItem(uint64_t) { return 0; }
    virtual uint64_t v61_UnsubscribeItem(uint64_t) { return 0; }
    virtual uint32_t v62_GetNumSubscribedItems() { return 0; }
    virtual uint32_t v63_GetSubscribedItems(uint64_t*, uint32_t) { return 0; }
    virtual uint32_t v64_GetItemState(uint64_t) { return 0; }
    virtual bool v65_GetItemInstallInfo(uint64_t, uint64_t*, char*, uint32_t, uint32_t*) { return false; }
    virtual bool v66_GetItemDownloadInfo(uint64_t, uint64_t*, uint64_t*) { return false; }
    virtual bool v67_DownloadItem(uint64_t, bool) { return false; }
    virtual bool v68_BInitWorkshopForGameServer(uint32_t, const char*) { return false; }
    virtual void v69_SuspendDownloads(bool) {}
    virtual uint64_t v70_StartPlaytimeTracking(uint64_t*, uint32_t) { return 0; }
    virtual uint64_t v71_StopPlaytimeTracking(uint64_t*, uint32_t) { return 0; }
    virtual uint64_t v72_StopPlaytimeTrackingForAllItems() { return 0; }
    virtual uint64_t v73_AddDependency(uint64_t, uint64_t) { return 0; }
    virtual uint64_t v74_RemoveDependency(uint64_t, uint64_t) { return 0; }
    virtual uint64_t v75_AddAppDependency(uint64_t, uint32_t) { return 0; }
    virtual uint64_t v76_RemoveAppDependency(uint64_t, uint32_t) { return 0; }
    virtual uint64_t v77_GetAppDependencies(uint64_t) { return 0; }
    virtual uint64_t v78_DeleteItem(uint64_t) { return 0; }
};

// ISteamRemoteStorage (STEAMREMOTESTORAGE_INTERFACE_VERSION014, 55 slots: 0..54)
class StubSteamRemoteStorage {
public:
    virtual bool v00_FileWrite(const char*, const void*, int) { return false; }
    virtual int v01_FileRead(const char*, void*, int) { return 0; }
    virtual uint64_t v02_FileWriteAsync(const char*, const void*, uint32_t) { return 0; }
    virtual uint64_t v03_FileReadAsync(const char*, uint32_t, uint32_t) { return 0; }
    virtual bool v04_FileReadAsyncComplete(uint64_t, void*, uint32_t) { return false; }
    virtual bool v05_FileForget(const char*) { return false; }
    virtual bool v06_FileDelete(const char*) { return false; }
    virtual uint64_t v07_FileShare(const char*) { return 0; }
    virtual bool v08_SetSyncPlatforms(const char*, int) { return false; }
    virtual uint64_t v09_FileWriteStreamOpen(const char*) { return 0; }
    virtual bool v10_FileWriteStreamWriteChunk(uint64_t, const void*, int) { return false; }
    virtual bool v11_FileWriteStreamClose(uint64_t) { return false; }
    virtual bool v12_FileWriteStreamCancel(uint64_t) { return false; }
    virtual bool v13_FileExists(const char*) { return false; }
    virtual bool v14_FilePersisted(const char*) { return false; }
    virtual int v15_GetFileSize(const char*) { return 0; }
    virtual int64_t v16_GetFileTimestamp(const char*) { return 0; }
    virtual int v17_GetSyncPlatforms(const char*) { return 0; }
    virtual int v18_GetFileCount() { return 0; }
    virtual const char* v19_GetFileNameAndSize(int, int*) { return ""; }
    virtual bool v20_GetQuota(uint64_t*, uint64_t*) { return false; }
    virtual bool v21_IsCloudEnabledForAccount() { return false; }
    virtual bool v22_IsCloudEnabledForApp() { return false; }
    virtual void v23_SetCloudEnabledForApp(bool) {}
    virtual uint64_t v24_UGCDownload(uint64_t, uint32_t) { return 0; }
    virtual bool v25_GetUGCDownloadProgress(uint64_t, int*, int*) { return false; }
    virtual bool v26_GetUGCDetails(uint64_t, uint32_t*, char**, int*, SteamID*) { return false; }
    virtual int v27_UGCRead(uint64_t, void*, int, uint32_t, int) { return 0; }
    virtual int v28_GetCachedUGCCount() { return 0; }
    virtual uint64_t v29_GetCachedUGCHandle(int) { return 0; }
    virtual uint64_t v30_PublishWorkshopFile(const char*, const char*, uint32_t, const char*, const char*, int, const void*, int) { return 0; }
    virtual uint64_t v31_CreatePublishedFileUpdateRequest(uint64_t) { return 0; }
    virtual bool v32_UpdatePublishedFileFile(uint64_t, const char*) { return false; }
    virtual bool v33_UpdatePublishedFilePreviewFile(uint64_t, const char*) { return false; }
    virtual bool v34_UpdatePublishedFileTitle(uint64_t, const char*) { return false; }
    virtual bool v35_UpdatePublishedFileDescription(uint64_t, const char*) { return false; }
    virtual bool v36_UpdatePublishedFileVisibility(uint64_t, int) { return false; }
    virtual bool v37_UpdatePublishedFileTags(uint64_t, const void*) { return false; }
    virtual uint64_t v38_CommitPublishedFileUpdate(uint64_t) { return 0; }
    virtual uint64_t v39_GetPublishedFileDetails(uint64_t, uint32_t) { return 0; }
    virtual uint64_t v40_DeletePublishedFile(uint64_t) { return 0; }
    virtual uint64_t v41_EnumerateUserPublishedFiles(uint32_t) { return 0; }
    virtual uint64_t v42_SubscribePublishedFile(uint64_t) { return 0; }
    virtual uint64_t v43_EnumerateUserSubscribedFiles(uint32_t) { return 0; }
    virtual uint64_t v44_UnsubscribePublishedFile(uint64_t) { return 0; }
    virtual bool v45_UpdatePublishedFileSetChangeDescription(uint64_t, const char*) { return false; }
    virtual uint64_t v46_GetPublishedItemVoteDetails(uint64_t) { return 0; }
    virtual uint64_t v47_UpdateUserPublishedItemVote(uint64_t, bool) { return 0; }
    virtual uint64_t v48_GetUserPublishedItemVoteDetails(uint64_t) { return 0; }
    virtual uint64_t v49_EnumerateUserSharedWorkshopFiles(SteamID, uint32_t, const void*, const void*) { return 0; }
    virtual uint64_t v50_PublishVideo(int, const char*, const char*, const char*, uint32_t, const char*, const char*, int, const void*) { return 0; }
    virtual uint64_t v51_SetUserPublishedFileAction(uint64_t, int) { return 0; }
    virtual uint64_t v52_EnumeratePublishedFilesByUserAction(int, uint32_t) { return 0; }
    virtual uint64_t v53_EnumeratePublishedWorkshopFiles(int, uint32_t, uint32_t, uint32_t, const void*, const void*) { return 0; }
    virtual uint64_t v54_UGCDownloadToLocation(uint64_t, const char*, uint32_t) { return 0; }
};

static StubSteamUserStats g_stubUserStats;
static StubSteamController g_stubController;
static StubSteamUGC g_stubUGC;
static StubSteamRemoteStorage g_stubRemoteStorage;

static void initVtablesOnce() {}

// ============================================================================
// Transport callbacks
// ============================================================================
static void onTransportPeerRequest(uint64_t remoteId) {
    P2PSessionRequest_t req{remoteId};
    enqueueCallback(kCbP2PSessionRequest, true, &req, sizeof(req));
}

static void onTransportPeerFail(uint64_t remoteId, uint8_t errCode) {
    P2PSessionConnectFail_t ev{};
    ev.m_steamIDRemote = remoteId;
    ev.m_eP2PSessionError = errCode;
    enqueueCallback(kCbP2PSessionConnectFail, true, &ev, sizeof(ev));
    enqueueCallback(kCbP2PSessionConnectFail, false, &ev, sizeof(ev));
}

static void onTransportClientWelcome(uint64_t lobbyId, uint64_t serverId, uint64_t /*hostId*/,
                                     const std::string& lobbyName, const std::string& /*levelName*/,
                                     bool success, const std::string& err) {
    if (success) {
        logMsg("onTransportClientWelcome: scheduling UI join lobby=%llu server=%llu ('%s')",
               lobbyId, serverId, lobbyName.c_str());
        queueClientJoinOnMainThread(lobbyId, serverId);
    } else {
        logMsg("onTransportClientWelcome FAILED: %s", err.c_str());
    }
}

// ============================================================================
// Boot / Init
// ============================================================================
static void bootRenetIfNeeded() {
    if (g_renetBooted) return;
    g_renetBooted = true;
    initVtablesOnce();
    logInit();
    loadConfig();

    auto& cfg = getConfig();
    g_steamModeBypass = (cfg.mode == Mode::SteamOrig);
    g_localUserId = makeUserSteamId(cfg.accountId);
    g_localServerId = makeServerSteamId(cfg.accountId);
    g_localName = cfg.playerName;

    if (!g_steamModeBypass && cfg.passThroughSteam && g_origInit) {
        g_realSteamAvailable = g_origInit();
        logMsg("Real Steam pass-through init: %s", g_realSteamAvailable ? "OK" : "NOT RUNNING (offline mode)");
        if (g_realSteamAvailable && !cfg.playerNameCustom && g_origFindUserIface && g_origGetHSteamUser) {
            void* fr = g_origFindUserIface(g_origGetHSteamUser(), "SteamFriends017");
            if (fr) {
                auto vt = *reinterpret_cast<void***>(fr);
                auto fn = reinterpret_cast<const char* (__thiscall*)(void*)>(vt[0]);
                const char* steamName = fn(fr);
                if (steamName && steamName[0]) {
                    g_localName = steamName;
                    if (cfg.instanceSlot > 0) {
                        char suf[16]{};
                        snprintf(suf, sizeof(suf), " (%d)", cfg.instanceSlot + 1);
                        g_localName += suf;
                    }
                    cfg.playerName = g_localName;
                    logMsg("Imported Steam persona name: '%s'", g_localName.c_str());
                }
            }
        }
    }

    if (!g_steamModeBypass) {
        TransportCallbacks cb{};
        cb.onPeerRequest = onTransportPeerRequest;
        cb.onPeerConnectFail = onTransportPeerFail;
        cb.onClientWelcome = onTransportClientWelcome;
        g_transport.init(cfg, cb);
        g_transport.updateLocalIdentity(g_localUserId, g_localName);
        installUiAndMainHooks();
    } else {
        logMsg("Mode=steam: bypassing Renet Steam interception");
    }

    logMsg("Renet booted: userSteamId=%llu name='%s' mode=%s",
           g_localUserId, g_localName.c_str(), modeToString(cfg.mode));
}

// ============================================================================
// Hooked steam_api.dll exports
// ============================================================================
static bool __cdecl hooked_SteamAPI_Init() {
    bootRenetIfNeeded();
    if (g_steamModeBypass) return g_origInit ? g_origInit() : false;
    g_contextCounter++;
    logMsg("SteamAPI_Init intercepted -> true (Renet active, ctxCounter=%u)", static_cast<unsigned>(g_contextCounter));
    return true;
}

static void __cdecl hooked_SteamAPI_Shutdown() {
    if (g_steamModeBypass) { if (g_origShutdown) g_origShutdown(); return; }
    shutdownRenet();
    if (g_realSteamAvailable && g_origShutdown) g_origShutdown();
}

static void __cdecl hooked_SteamAPI_RunCallbacks() {
    if (g_steamModeBypass) { if (g_origRunCallbacks) g_origRunCallbacks(); return; }
    if (g_realSteamAvailable && g_origRunCallbacks) g_origRunCallbacks();
    dispatchEvents(false);
}

static int __cdecl hooked_SteamAPI_GetHSteamUser() {
    if (g_steamModeBypass || g_realSteamAvailable) return g_origGetHSteamUser ? g_origGetHSteamUser() : 1;
    return 1;
}

static void __cdecl hooked_SteamAPI_RegisterCallback(void* pCallback, int iCallback) {
    if (g_steamModeBypass) { if (g_origRegCb) g_origRegCb(pCallback, iCallback); return; }
    if (!pCallback) return;
    auto* cb = static_cast<CCallbackBaseRaw*>(pCallback);
    bool isGs = (cb->flags & 2) != 0;
    cb->m_iCallback = iCallback;
    cb->flags |= 1; // k_ECallbackFlagsRegistered
    {
        std::lock_guard<std::mutex> lk(g_cbMutex);
        g_callbacks.push_back(RegCallback{cb, iCallback, isGs});
    }
    if (g_realSteamAvailable && g_origRegCb &&
        iCallback != kCbLobbyCreated && iCallback != kCbLobbyEnter && iCallback != kCbLobbyMatchList &&
        iCallback != kCbP2PSessionRequest && iCallback != kCbP2PSessionConnectFail &&
        iCallback != kCbSteamServersConnected && iCallback != kCbGSPolicyResponse) {
        g_origRegCb(pCallback, iCallback);
    }
}

static void __cdecl hooked_SteamAPI_UnregisterCallback(void* pCallback) {
    if (g_steamModeBypass) { if (g_origUnregCb) g_origUnregCb(pCallback); return; }
    if (!pCallback) return;
    {
        std::lock_guard<std::mutex> lk(g_cbMutex);
        g_callbacks.erase(std::remove_if(g_callbacks.begin(), g_callbacks.end(),
                          [pCallback](const RegCallback& r) { return r.ptr == pCallback; }),
                          g_callbacks.end());
    }
    if (g_realSteamAvailable && g_origUnregCb) g_origUnregCb(pCallback);
}

static void __cdecl hooked_SteamAPI_RegisterCallResult(void* pCallback, uint64_t hAPICall) {
    if (g_steamModeBypass) { if (g_origRegCr) g_origRegCr(pCallback, hAPICall); return; }
    if (!pCallback) return;
    if ((hAPICall & 0xFFFFFF0000000000ULL) == 0x52454E0000000000ULL) {
        std::lock_guard<std::mutex> lk(g_cbMutex);
        g_callResults.push_back(RegCallResult{static_cast<CCallbackBaseRaw*>(pCallback), hAPICall});
    } else if (g_realSteamAvailable && g_origRegCr) {
        g_origRegCr(pCallback, hAPICall);
    }
}

static void __cdecl hooked_SteamAPI_UnregisterCallResult(void* pCallback, uint64_t hAPICall) {
    if (g_steamModeBypass) { if (g_origUnregCr) g_origUnregCr(pCallback, hAPICall); return; }
    if ((hAPICall & 0xFFFFFF0000000000ULL) == 0x52454E0000000000ULL) {
        std::lock_guard<std::mutex> lk(g_cbMutex);
        g_callResults.erase(std::remove_if(g_callResults.begin(), g_callResults.end(),
                            [pCallback, hAPICall](const RegCallResult& r) { return r.ptr == pCallback && r.handle == hAPICall; }),
                            g_callResults.end());
    } else if (g_realSteamAvailable && g_origUnregCr) {
        g_origUnregCr(pCallback, hAPICall);
    }
}

static void* __cdecl hooked_SteamInternal_ContextInit(void* pContextInitData) {
    if (g_steamModeBypass) return g_origCtxInit ? g_origCtxInit(pContextInitData) : nullptr;
    if (!pContextInitData) return nullptr;
    auto* ctx = static_cast<ContextInitData*>(pContextInitData);
    if (ctx->counter != g_contextCounter) {
        ctx->counter = g_contextCounter;
        if (ctx->initFn) ctx->initFn(&ctx->iface);
    }
    return &ctx->iface;
}

static void* __cdecl hooked_SteamInternal_FindOrCreateUserInterface(int hSteamUser, const char* pchVersion) {
    if (g_steamModeBypass) return g_origFindUserIface ? g_origFindUserIface(hSteamUser, pchVersion) : nullptr;
    if (!pchVersion) return nullptr;
    initVtablesOnce();

    if (strncmp(pchVersion, "SteamNetworking", 15) == 0)  return &g_ifaceNetworkingUser;
    if (strncmp(pchVersion, "SteamMatchMaking", 16) == 0) return &g_ifaceMatchmaking;
    if (strncmp(pchVersion, "SteamUser0", 10) == 0)       return &g_ifaceUser;
    if (strncmp(pchVersion, "SteamFriends", 12) == 0)     return &g_ifaceFriends;
    if (strncmp(pchVersion, "SteamUtils", 10) == 0)       return &g_ifaceUtils;

    // Non-multiplayer interfaces: pass through to real Steam when available!
    if (g_realSteamAvailable && g_origFindUserIface) {
        return g_origFindUserIface(hSteamUser, pchVersion);
    }
    if (strncmp(pchVersion, "STEAMUSERSTATS_INTERFACE_VERSION", 32) == 0) return &g_stubUserStats;
    if (strncmp(pchVersion, "SteamController", 15) == 0)                  return &g_stubController;
    if (strncmp(pchVersion, "STEAMUGC_INTERFACE_VERSION", 26) == 0)       return &g_stubUGC;
    if (strncmp(pchVersion, "STEAMREMOTESTORAGE_INTERFACE_VERSION", 36) == 0) return &g_stubRemoteStorage;
    logMsg("WARNING: unknown Steam user interface '%s' requested offline", pchVersion);
    return &g_stubUserStats;
}

static void* __cdecl hooked_SteamInternal_FindOrCreateGameServerInterface(int hSteamUser, const char* pchVersion) {
    if (g_steamModeBypass) return g_origFindGsIface ? g_origFindGsIface(hSteamUser, pchVersion) : nullptr;
    if (!pchVersion) return nullptr;
    initVtablesOnce();

    if (strncmp(pchVersion, "SteamGameServer0", 16) == 0) return &g_ifaceGameServer;
    if (strncmp(pchVersion, "SteamNetworking", 15) == 0)  return &g_ifaceNetworkingGs;
    logMsg("WARNING: unknown Steam gameserver interface '%s' requested", pchVersion);
    return &g_stubUserStats;
}

static bool __cdecl hooked_SteamInternal_GameServer_Init(uint32_t unIP, uint16_t usPort, uint16_t usGamePort,
                                                         uint16_t usQueryPort, int eServerMode, const char* pchVersion) {
    if (g_steamModeBypass) {
        return g_origGsInit ? g_origGsInit(unIP, usPort, usGamePort, usQueryPort, eServerMode, pchVersion) : false;
    }
    g_contextCounter++;
    g_gsLoggedOn = false;
    logMsg("SteamInternal_GameServer_Init intercepted -> true (ctxCounter=%u)", static_cast<unsigned>(g_contextCounter));
    return true;
}

static void __cdecl hooked_SteamGameServer_Shutdown() {
    if (g_steamModeBypass) { if (g_origGsShutdown) g_origGsShutdown(); return; }
    g_gsLoggedOn = false;
    g_contextCounter++;
    g_transport.stopHost();
    logMsg("SteamGameServer_Shutdown intercepted");
}

static void __cdecl hooked_SteamGameServer_RunCallbacks() {
    if (g_steamModeBypass) { if (g_origGsRunCallbacks) g_origGsRunCallbacks(); return; }
    dispatchEvents(true);
}

static int __cdecl hooked_SteamGameServer_GetHSteamUser() {
    if (g_steamModeBypass) return g_origGsGetHSteamUser ? g_origGsGetHSteamUser() : 1;
    return 1;
}

// ============================================================================
// IAT patching helper (safe inside DllMain)
// ============================================================================
static bool patchIatImport(HMODULE mod, const char* dllName, const char* fnName, void* hookFn, void** outOrig) {
    if (!mod) return false;
    auto* base = reinterpret_cast<uint8_t*>(mod);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);

    for (; imp->Name; ++imp) {
        const char* name = reinterpret_cast<const char*>(base + imp->Name);
        if (_stricmp(name, dllName) != 0) continue;
        auto* oft = reinterpret_cast<IMAGE_THUNK_DATA*>(
            base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* ft = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
        for (; oft->u1.AddressOfData; ++oft, ++ft) {
            if (IMAGE_SNAP_BY_ORDINAL(oft->u1.Ordinal)) continue;
            auto* byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + oft->u1.AddressOfData);
            if (strcmp(reinterpret_cast<const char*>(byName->Name), fnName) == 0) {
                void** slot = reinterpret_cast<void**>(&ft->u1.Function);
                if (outOrig) *outOrig = *slot;
                DWORD oldProt = 0;
                if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) return false;
                *slot = hookFn;
                VirtualProtect(slot, sizeof(void*), oldProt, &oldProt);
                return true;
            }
        }
    }
    return false;
}

bool installSteamIatHooks() {
    HMODULE exe = GetModuleHandleW(nullptr);
    if (!exe) return false;
    struct Entry { const char* name; void* hook; void** orig; };
    const Entry table[] = {
        {"SteamAPI_Init",                              (void*)&hooked_SteamAPI_Init,                              (void**)&g_origInit},
        {"SteamAPI_Shutdown",                          (void*)&hooked_SteamAPI_Shutdown,                          (void**)&g_origShutdown},
        {"SteamAPI_RunCallbacks",                      (void*)&hooked_SteamAPI_RunCallbacks,                      (void**)&g_origRunCallbacks},
        {"SteamAPI_GetHSteamUser",                     (void*)&hooked_SteamAPI_GetHSteamUser,                     (void**)&g_origGetHSteamUser},
        {"SteamAPI_RegisterCallback",                  (void*)&hooked_SteamAPI_RegisterCallback,                  (void**)&g_origRegCb},
        {"SteamAPI_UnregisterCallback",                (void*)&hooked_SteamAPI_UnregisterCallback,                (void**)&g_origUnregCb},
        {"SteamAPI_RegisterCallResult",                (void*)&hooked_SteamAPI_RegisterCallResult,                (void**)&g_origRegCr},
        {"SteamAPI_UnregisterCallResult",              (void*)&hooked_SteamAPI_UnregisterCallResult,              (void**)&g_origUnregCr},
        {"SteamInternal_ContextInit",                  (void*)&hooked_SteamInternal_ContextInit,                  (void**)&g_origCtxInit},
        {"SteamInternal_FindOrCreateUserInterface",    (void*)&hooked_SteamInternal_FindOrCreateUserInterface,    (void**)&g_origFindUserIface},
        {"SteamInternal_FindOrCreateGameServerInterface",(void*)&hooked_SteamInternal_FindOrCreateGameServerInterface,(void**)&g_origFindGsIface},
        {"SteamInternal_GameServer_Init",              (void*)&hooked_SteamInternal_GameServer_Init,              (void**)&g_origGsInit},
        {"SteamGameServer_Shutdown",                   (void*)&hooked_SteamGameServer_Shutdown,                   (void**)&g_origGsShutdown},
        {"SteamGameServer_RunCallbacks",               (void*)&hooked_SteamGameServer_RunCallbacks,               (void**)&g_origGsRunCallbacks},
        {"SteamGameServer_GetHSteamUser",              (void*)&hooked_SteamGameServer_GetHSteamUser,              (void**)&g_origGsGetHSteamUser},
    };
    int hooked = 0;
    for (const auto& e : table) {
        if (patchIatImport(exe, "steam_api.dll", e.name, e.hook, e.orig)) {
            ++hooked;
        }
    }
    return hooked > 0;
}

// ============================================================================
// Public helpers & main-thread automation
// ============================================================================
RenetTransport& getTransport() { return g_transport; }
uint64_t getLocalUserSteamId() { return g_localUserId; }
std::string getLocalPersonaName() { return g_localName; }
bool isRenetActive() { return g_renetBooted && !g_steamModeBypass; }

void setLocalPersonaName(const std::string& name) {
    if (name.empty()) return;
    g_localName = name;
    auto& cfg = getConfig();
    cfg.playerName = name;
    cfg.playerNameCustom = true;
    saveConfig();
    g_transport.updateLocalIdentity(g_localUserId, g_localName);
}

void queueClientJoinOnMainThread(uint64_t lobbySteamId, uint64_t serverSteamId) {
    std::lock_guard<std::mutex> lk(g_actionMutex);
    g_pendingJoin = true;
    g_pendingJoinLobbyId = lobbySteamId;
    g_pendingJoinServerId = serverSteamId;
}

void queueHostOnMainThread() {
    std::lock_guard<std::mutex> lk(g_actionMutex);
    g_pendingHost = true;
}

void queueDisconnectOnMainThread() {
    std::lock_guard<std::mutex> lk(g_actionMutex);
    g_pendingDisconnect = true;
}

bool consumeForceHostReturnValue() {
    return g_forceHostReturn.exchange(false);
}

void onMainThreadFrame(void* clientPtr) {
    if (!clientPtr || g_steamModeBypass) return;
    uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* client = reinterpret_cast<uint8_t*>(clientPtr);

    // Fire CLI action ~1.2s after first Client::draw so menus/resources finish initializing
    if (!g_cliActionFired) {
        if (g_firstDrawMs == 0) g_firstDrawMs = GetTickCount64();
        if (GetTickCount64() - g_firstDrawMs >= 1200) {
            g_cliActionFired = true;
            auto& cfg = getConfig();
            if (cfg.cliHost) {
                logMsg("CLI: triggering --renet-host");
                queueHostOnMainThread();
            } else if (!cfg.cliJoinCode.empty()) {
                logMsg("CLI: triggering --renet-join %s", cfg.cliJoinCode.c_str());
                g_transport.connectRoom(cfg.cliJoinCode, cfg.relayUrl, cfg.projectKey);
            } else if (!cfg.cliJoinIp.empty()) {
                logMsg("CLI: triggering --renet-ip %s", cfg.cliJoinIp.c_str());
                g_transport.connectDirectIp(cfg.cliJoinIp, cfg.udpPort);
            }
        }
    }

    bool doHost = false, doJoin = false, doDisc = false;
    uint64_t jLobby = 0, jServer = 0;
    {
        std::lock_guard<std::mutex> lk(g_actionMutex);
        doHost = g_pendingHost; g_pendingHost = false;
        doJoin = g_pendingJoin; g_pendingJoin = false;
        jLobby = g_pendingJoinLobbyId; jServer = g_pendingJoinServerId;
        doDisc = g_pendingDisconnect; g_pendingDisconnect = false;
    }

    using PFN_NetMenuSetOpen     = void (__thiscall*)(void* netMenu, bool open);
    using PFN_GameEngineSetNet   = void (__thiscall*)(void* gameEngine, bool networked, bool online);
    using PFN_ClientInitLobby    = bool (__thiscall*)(void* client, SteamID lobbyId);
    using PFN_ClientDisconnect   = void (__thiscall*)(void* client);

    auto fnSetOpen     = reinterpret_cast<PFN_NetMenuSetOpen>(base + 0x2b9240);
    auto fnSetNet      = reinterpret_cast<PFN_GameEngineSetNet>(base + 0x1c8360);
    auto fnInitLobby   = reinterpret_cast<PFN_ClientInitLobby>(base + 0x14cf60);
    auto fnDisconnect  = reinterpret_cast<PFN_ClientDisconnect>(base + 0x15de80);

    if (doDisc) {
        logMsg("Executing main-thread Disconnect");
        fnDisconnect(client);
    }

    if (doHost) {
        void* netMenu = *reinterpret_cast<void**>(client + 0x1480);
        if (netMenu) {
            if (!*reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(netMenu) + 0x104)) {
                fnSetOpen(netMenu, true);
            }
            g_forceHostReturn.store(true);
            logMsg("Executing main-thread Host via native NetMenu::step -> NETMENU_HOST_STEAM(3)");
        }
    }

    if (doJoin && jLobby != 0) {
        void* netMenu = *reinterpret_cast<void**>(client + 0x1480);
        if (netMenu) {
            if (!*reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(netMenu) + 0x104)) {
                fnSetOpen(netMenu, true);
            }
            *reinterpret_cast<int*>(client + 0x1488) = 0; // connectAttempts
            *reinterpret_cast<int*>(client + 0x1484) = 0; // netLoadingFrames
            fnSetNet(client + 0x24, true, true);
            logMsg("Executing main-thread Client::initiateLobbyConnection(lobby=%llu server=%llu)", jLobby, jServer);
            fnInitLobby(client, SteamID(jLobby));
        }
    }
}

void shutdownRenet() {
    g_transport.shutdown();
    releaseInstanceSlot();
    logShutdown();
}

} // namespace renet
