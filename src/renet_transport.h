#pragma once

#include "renet_config.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace renet {

// Matches verified Vagante SteamID bit layouts.
inline constexpr uint64_t kUserSteamIdBase   = 0x0110000100000000ULL;
inline constexpr uint64_t kServerSteamIdBase = 0x0140000000000000ULL;
inline constexpr uint64_t kLobbySteamIdBase  = 0x0184000000000000ULL;

inline uint64_t makeUserSteamId(uint32_t accountId) {
    return kUserSteamIdBase | static_cast<uint64_t>(accountId ? accountId : 1u);
}
inline uint64_t makeServerSteamId(uint32_t id) {
    return kServerSteamIdBase | static_cast<uint64_t>(id ? id : 1u);
}
inline uint64_t makeLobbySteamId(uint32_t id) {
    return kLobbySteamIdBase | static_cast<uint64_t>(id ? id : 1u);
}

enum class TransportState : int {
    Idle = 0,
    HostingStarting = 1,
    Hosting = 2,
    ClientConnecting = 3,
    ClientConnected = 4,
    Failed = 5,
};

struct PeerInfo {
    uint64_t steamId = 0;
    std::string name;
    int rttMs = 0;
    bool viaRoom = false;       // true = PurrNet Room (PurrLay/WebRTC), false = Direct UDP/LAN
    bool isLoopback = false;    // true = Host's own local client
    bool isServer = false;      // true = remote server endpoint on client side
    std::string addrText;
};

struct LobbyEntry {
    uint64_t lobbySteamId = 0;
    uint64_t serverSteamId = 0;
    std::string serverName;
    std::string gameVersion;
    std::string levelName;
    std::string roomCode;
    std::string ip;
    uint16_t udpPort = 0;
    int playerCount = 0;
    int maxPlayers = 4;
    bool joinable = true;
    uint64_t lastSeenMs = 0;
};

struct TransportCallbacks {
    // Called on the pump thread (must be thread-safe in receiver!)
    std::function<void(uint64_t remoteSteamId)> onPeerRequest;
    std::function<void(uint64_t remoteSteamId, uint8_t errCode)> onPeerConnectFail;
    std::function<void(uint64_t lobbyId, uint64_t serverId, uint64_t hostId,
                       const std::string& lobbyName, const std::string& levelName,
                       bool success, const std::string& err)> onClientWelcome;
    std::function<void()> onLobbyListUpdated;
};

struct TransportStatus {
    TransportState state = TransportState::Idle;
    std::string roomCode;
    std::string localLanIp;
    uint16_t udpPort = 0;
    bool udpActive = false;
    bool roomActive = false;
    std::string relayUrl;
    std::string error;
    std::string statusText;
    uint64_t lobbySteamId = 0;
    uint64_t serverSteamId = 0;
    uint64_t hostSteamId = 0;
    int pingMs = 0;
    std::vector<PeerInfo> peers;
    std::vector<LobbyEntry> lanLobbies;
};

class RenetTransport {
public:
    RenetTransport();
    ~RenetTransport();

    void init(const Config& cfg, const TransportCallbacks& cb);
    void shutdown();

    void updateLocalIdentity(uint64_t userSteamId, const std::string& name);
    void updateServerMetadata(uint64_t lobbySteamId, uint64_t serverSteamId,
                              const std::string& serverName,
                              const std::map<std::string, std::string>& lobbyData,
                              int maxPlayers, bool joinable);
    void clearServerMetadata();

    // Host / Client control (thread-safe, asynchronous)
    bool startHost(Mode mode, uint16_t udpPort, const std::string& relayUrl, const std::string& projectKey,
                   uint64_t lobbySteamId, uint64_t serverSteamId, const std::string& lobbyName);
    void stopHost();

    bool connectRoom(const std::string& roomCode, const std::string& relayUrl, const std::string& projectKey);
    bool connectDirectIp(const std::string& ipPort, uint16_t defaultPort);
    void disconnectClient();

    // P2P packet API matching ISteamNetworking006 (thread-safe)
    bool sendP2P(bool fromServer, uint64_t toSteamId, const void* data, uint32_t size, int sendType, int channel);
    bool isP2PAvailable(bool forServer, uint32_t* outSize, int channel);
    bool readP2P(bool forServer, void* dest, uint32_t destSize, uint32_t* outSize, uint64_t* outRemoteId, int channel);
    void acceptP2PSession(bool fromServer, uint64_t remoteSteamId);
    bool closeP2PSession(bool fromServer, uint64_t remoteSteamId);
    bool getP2PSessionState(bool fromServer, uint64_t remoteSteamId,
                            bool* active, bool* connecting, bool* usingRelay,
                            uint32_t* remoteIpHostOrder, uint16_t* remotePort,
                            int32_t* queuedBytes, int32_t* queuedPackets);

    // Lobby metadata & members mirrored from host (on client) or local (on host)
    std::string getLobbyData(uint64_t lobbyId, const std::string& key);
    std::vector<std::pair<std::string, std::string>> getAllLobbyData(uint64_t lobbyId);
    std::vector<uint64_t> getLobbyMembers(uint64_t lobbyId);
    std::string getPeerName(uint64_t steamId);
    uint64_t getLobbyOwner(uint64_t lobbyId);
    bool getLobbyGameServer(uint64_t lobbyId, uint64_t* outServerId);
    std::vector<LobbyEntry> getDiscoveredLobbies();
    TransportStatus getStatus();

    // Optional test helper: simulate random drop percentage (0..100) on outgoing datagrams
    void setSimulatedDropPercent(int pct);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

// Utility helpers
std::string detectLocalLanIp();
bool copyTextToClipboard(const std::string& text);
std::string readTextFromClipboard();

} // namespace renet
