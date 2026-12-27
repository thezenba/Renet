#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "renet_transport.h"
#include "renet_log.h"

#include "renet_purr_bridge.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <random>
#include <sstream>

namespace renet {

static constexpr uint8_t kMagic0 = 'R';
static constexpr uint8_t kMagic1 = 'N';
static constexpr uint16_t kProtoVersion = 1;

enum PacketType : uint8_t {
    PKT_UNREL     = 0x01,
    PKT_REL       = 0x02,
    PKT_ACK       = 0x03,
    PKT_HELLO     = 0x10,
    PKT_WELCOME   = 0x11,
    PKT_PEER_LIST = 0x12,
    PKT_PING      = 0x13,
    PKT_PONG      = 0x14,
    PKT_BYE       = 0x15,
};

static constexpr uint8_t FRAG_FIRST = 0x01;
static constexpr uint8_t FRAG_LAST  = 0x02;

static constexpr size_t kMaxUnrelPayload = 1100;
static constexpr size_t kMaxRelChunk     = 1000;
static constexpr size_t kMaxReassembled  = 256 * 1024;
static constexpr uint32_t kRelWindow     = 64;
static constexpr uint64_t kRetransmitMs  = 80;
static constexpr uint64_t kPingEveryMs   = 1000;
static constexpr uint64_t kPeerTimeoutMs = 15000;
static constexpr uint64_t kHelloEveryMs  = 500;
static constexpr uint64_t kConnectWaitMs = 20000;

static constexpr char kBeaconMagic[6] = {'R', 'N', 'B', 'C', 'N', '1'};

static uint64_t nowMs() {
    return GetTickCount64();
}

static bool addrKeyLess(const renet_purr_addr& a, const renet_purr_addr& b) {
    if (a.kind != b.kind) return a.kind < b.kind;
    if (a.host != b.host) return a.host < b.host;
    return a.port < b.port;
}

struct AddrKey {
    renet_purr_addr a{};
    bool operator<(const AddrKey& o) const { return addrKeyLess(a, o.a); }
    bool operator==(const AddrKey& o) const { return renet_purr_addr_equal(a, o.a); }
};

static std::string formatAddr(const renet_purr_addr& a) {
    char buf[96]{};
    renet_purr_addr_format(a, buf, sizeof(buf));
    return buf;
}

static bool isRoomAddr(const renet_purr_addr& a) {
    return a.kind == RENET_ADDR_ROOM;
}

// Little-endian serialization helpers
static void wrU8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
static void wrU16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFF));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}
static void wrU32(std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
}
static void wrU64(std::vector<uint8_t>& b, uint64_t v) {
    for (int i = 0; i < 8; ++i) b.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
}
static void wrStr(std::vector<uint8_t>& b, const std::string& s, size_t maxLen = 255) {
    size_t n = std::min(s.size(), maxLen);
    wrU8(b, static_cast<uint8_t>(n));
    b.insert(b.end(), s.begin(), s.begin() + static_cast<ptrdiff_t>(n));
}
static void wrStr16(std::vector<uint8_t>& b, const std::string& s, size_t maxLen = 4096) {
    size_t n = std::min(s.size(), maxLen);
    wrU16(b, static_cast<uint16_t>(n));
    b.insert(b.end(), s.begin(), s.begin() + static_cast<ptrdiff_t>(n));
}

struct Reader {
    const uint8_t* p = nullptr;
    size_t n = 0;
    size_t at = 0;
    bool ok = true;

    uint8_t u8() {
        if (at + 1 > n) { ok = false; return 0; }
        return p[at++];
    }
    uint16_t u16() {
        if (at + 2 > n) { ok = false; return 0; }
        uint16_t v = static_cast<uint16_t>(p[at]) | (static_cast<uint16_t>(p[at + 1]) << 8);
        at += 2;
        return v;
    }
    uint32_t u32() {
        if (at + 4 > n) { ok = false; return 0; }
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(p[at + i]) << (i * 8);
        at += 4;
        return v;
    }
    uint64_t u64() {
        if (at + 8 > n) { ok = false; return 0; }
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(p[at + i]) << (i * 8);
        at += 8;
        return v;
    }
    std::string str() {
        uint8_t len = u8();
        if (!ok || at + len > n) { ok = false; return {}; }
        std::string s(reinterpret_cast<const char*>(p + at), len);
        at += len;
        return s;
    }
    std::string str16() {
        uint16_t len = u16();
        if (!ok || at + len > n) { ok = false; return {}; }
        std::string s(reinterpret_cast<const char*>(p + at), len);
        at += len;
        return s;
    }
};

struct QueuedPacket {
    uint64_t remoteSteamId = 0;
    int channel = 0;
    std::vector<uint8_t> payload;
};

struct OutgoingReq {
    bool fromServer = false;
    uint64_t toSteamId = 0;
    int channel = 0;
    bool reliable = false;
    std::vector<uint8_t> payload;
};

struct RelOutFrame {
    uint32_t seq = 0;
    std::vector<uint8_t> packet; // Full framed packet (header + chunk)
    uint64_t firstSentMs = 0;
    uint64_t lastSentMs = 0;
    bool acked = false;
};

struct RelInFrame {
    uint8_t channel = 0;
    uint8_t fragFlags = 0;
    std::vector<uint8_t> chunk;
};

struct PeerLink {
    uint64_t steamId = 0;
    std::string name;
    renet_purr_addr addr{};
    bool isServer = false;
    bool viaRoom = false;
    bool accepted = false;

    uint64_t lastHeardMs = 0;
    uint64_t lastPingMs = 0;
    int rttMs = 0;

    // Reliable ARQ send state
    uint32_t nextSendSeq = 1;
    std::deque<RelOutFrame> inFlight;
    std::deque<std::vector<uint8_t>> pendingRelChunks; // {channel, fragFlags, chunk...}

    // Reliable ARQ recv state
    uint32_t recvExpectedSeq = 1;  // Lowest seq not yet delivered in-order
    uint32_t highestRecvSeq = 0;   // For ACK + ackBits
    uint32_t recvAckBits = 0;
    bool ackDirty = false;
    uint64_t lastAckSentMs = 0;
    std::map<uint32_t, RelInFrame> reorderBuf;

    // Per-channel fragment reassembly
    std::map<uint8_t, std::vector<uint8_t>> reassembly;
};

enum class CmdType {
    StartHost,
    StopHost,
    ConnectRoom,
    ConnectIp,
    DisconnectClient,
};

struct Command {
    CmdType type{};
    Mode mode = Mode::Hybrid;
    uint16_t udpPort = 7777;
    std::string relayUrl;
    std::string projectKey;
    std::string target; // room code or ip:port
    uint64_t lobbySteamId = 0;
    uint64_t serverSteamId = 0;
    std::string lobbyName;
};

struct RenetTransport::Impl {
    std::mutex mutex;
    Config cfg{};
    TransportCallbacks cb{};

    uint64_t localUserSteamId = 0;
    std::string localName = "Vagante";
    std::string localLanIp = "127.0.0.1";

    // Host metadata
    bool hostMetaActive = false;
    uint64_t hostLobbyId = 0;
    uint64_t hostServerId = 0;
    std::string hostLobbyName;
    std::map<std::string, std::string> hostLobbyData;
    int hostMaxPlayers = 4;
    bool hostJoinable = true;

    // Client mirrored lobby metadata
    uint64_t clientLobbyId = 0;
    uint64_t clientServerId = 0;
    uint64_t clientHostSteamId = 0;
    std::map<std::string, std::string> clientLobbyData;
    std::vector<std::pair<uint64_t, std::string>> clientMembers;

    // Runtime state (visible under mutex)
    TransportState state = TransportState::Idle;
    std::string activeRoomCode;
    uint16_t activeUdpPort = 0;
    bool udpActive = false;
    bool roomActive = false;
    std::string activeRelayUrl;
    std::string lastError;
    std::string statusText = "Desconectado";
    int clientPingMs = 0;
    std::vector<PeerInfo> snapshotPeers;
    std::vector<LobbyEntry> discoveredLobbies;

    // Packet queues (protected by mutex)
    std::deque<QueuedPacket> serverInbox; // ch0 & ch1
    std::deque<QueuedPacket> clientInbox; // ch0 & ch1
    std::deque<OutgoingReq> outgoing;
    std::deque<Command> commands;

    // Loopback state
    bool loopbackConnected = false;

    // Pump-thread owned objects
    HANDLE thread = nullptr;
    HANDLE wakeEvent = nullptr;
    std::atomic<bool> stopFlag{false};
    std::atomic<int> simDropPct{0};
    std::mt19937 rng{std::random_device{}()};

    bool wsaStarted = false;
    bool hasHostTransport = false;
    renet_purr_handle* hostTransport = nullptr;
    bool hasClientTransport = false;
    renet_purr_handle* clientTransport = nullptr;

    SOCKET discSock = INVALID_SOCKET;
    uint16_t discBoundPort = 0;
    uint64_t lastBeaconMs = 0;
    uint64_t lastHelloMs = 0;
    uint64_t connectStartMs = 0;
    bool welcomeReceived = false;
    std::string pendingRoomCode;
    renet_purr_addr clientServerAddr{};
    std::string clientTargetAddrText;

    // Pump-thread owned peer links
    std::map<uint64_t, PeerLink> serverPeers;
    std::map<AddrKey, uint64_t> serverAddrToPeer;
    PeerLink clientLink{};
    bool clientLinkActive = false;
    uint64_t lastPeerListMs = 0;

    // Helpers
    void ensureWsa() {
        if (wsaStarted) return;
        WSADATA w{};
        if (WSAStartup(MAKEWORD(2, 2), &w) == 0) {
            wsaStarted = true;
        }
    }

    void closeDiscoverySocket() {
        if (discSock != INVALID_SOCKET) {
            closesocket(discSock);
            discSock = INVALID_SOCKET;
            discBoundPort = 0;
        }
    }

    void openDiscoverySocket(uint16_t basePort) {
        if (discSock != INVALID_SOCKET) return;
        ensureWsa();
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) return;
        BOOL bcast = TRUE;
        setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));
        BOOL reuse = TRUE;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);

        // Try basePort, then basePort+1 (for same-PC 2-instance testing), then ephemeral
        uint16_t candidates[3] = {basePort, static_cast<uint16_t>(basePort + 1), 0};
        for (uint16_t p : candidates) {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_addr.s_addr = htonl(INADDR_ANY);
            a.sin_port = htons(p);
            if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0) {
                discSock = s;
                sockaddr_in actual{};
                int len = sizeof(actual);
                if (getsockname(s, reinterpret_cast<sockaddr*>(&actual), &len) == 0) {
                    discBoundPort = ntohs(actual.sin_port);
                } else {
                    discBoundPort = p;
                }
                logMsg("LAN discovery socket bound on UDP port %u", discBoundPort);
                return;
            }
        }
        closesocket(s);
    }

    void sendRaw(renet_purr_handle* t, const renet_purr_addr& to, const uint8_t* data, size_t size) {
        int drop = simDropPct.load();
        if (drop > 0) {
            std::uniform_int_distribution<int> d(0, 99);
            if (d(rng) < drop) {
                return; // simulated drop for ARQ test
            }
        }
        renet_purr_send(t, to, data, static_cast<uint32_t>(size));
    }

    void updateAckWindow(PeerLink& peer, uint32_t seq) {
        if (peer.highestRecvSeq == 0) {
            peer.highestRecvSeq = seq;
            peer.recvAckBits = 0;
        } else {
            int32_t diff = static_cast<int32_t>(seq - peer.highestRecvSeq);
            if (diff > 0) {
                if (diff < 32) {
                    peer.recvAckBits = ((peer.recvAckBits << diff) | (1u << (diff - 1)));
                } else {
                    peer.recvAckBits = 0;
                }
                peer.highestRecvSeq = seq;
            } else if (diff < 0) {
                uint32_t bit = static_cast<uint32_t>(-diff - 1);
                if (bit < 32) peer.recvAckBits |= (1u << bit);
            }
        }
        peer.ackDirty = true;
    }

    void processAck(PeerLink& peer, uint32_t ack, uint32_t ackBits) {
        if (ack == 0) return;
        for (auto& f : peer.inFlight) {
            if (f.acked) continue;
            if (f.seq == ack) {
                f.acked = true;
            } else {
                int32_t diff = static_cast<int32_t>(ack - f.seq);
                if (diff > 0 && diff <= 32) {
                    uint32_t bit = static_cast<uint32_t>(diff - 1);
                    if (ackBits & (1u << bit)) f.acked = true;
                }
            }
        }
        while (!peer.inFlight.empty() && peer.inFlight.front().acked) {
            peer.inFlight.pop_front();
        }
    }

    void enqueueReliableMessage(PeerLink& peer, uint8_t channel, const uint8_t* data, size_t size) {
        if (size == 0) return;
        size_t offset = 0;
        while (offset < size) {
            size_t chunk = std::min(kMaxRelChunk, size - offset);
            uint8_t flags = 0;
            if (offset == 0) flags |= FRAG_FIRST;
            if (offset + chunk >= size) flags |= FRAG_LAST;
            std::vector<uint8_t> item;
            item.reserve(2 + chunk);
            item.push_back(channel);
            item.push_back(flags);
            item.insert(item.end(), data + offset, data + offset + chunk);
            peer.pendingRelChunks.push_back(std::move(item));
            offset += chunk;
        }
    }

    void flushPeerSend(renet_purr_handle* t, PeerLink& peer, uint64_t now) {
        // Send queued reliable chunks up to window limit
        while (!peer.pendingRelChunks.empty() && peer.inFlight.size() < kRelWindow) {
            auto item = std::move(peer.pendingRelChunks.front());
            peer.pendingRelChunks.pop_front();

            uint32_t seq = peer.nextSendSeq++;
            if (seq == 0) seq = peer.nextSendSeq++; // reserve 0 as invalid
            uint8_t channel = item[0];
            uint8_t fragFlags = item[1];

            std::vector<uint8_t> pkt;
            pkt.reserve(17 + item.size() - 2);
            wrU8(pkt, kMagic0);
            wrU8(pkt, kMagic1);
            wrU8(pkt, PKT_REL);
            wrU8(pkt, channel);
            wrU32(pkt, seq);
            wrU32(pkt, peer.highestRecvSeq);
            wrU32(pkt, peer.recvAckBits);
            wrU8(pkt, fragFlags);
            pkt.insert(pkt.end(), item.begin() + 2, item.end());

            RelOutFrame f{};
            f.seq = seq;
            f.packet = std::move(pkt);
            f.firstSentMs = now;
            f.lastSentMs = now;
            f.acked = false;

            sendRaw(t, peer.addr, f.packet.data(), f.packet.size());
            peer.inFlight.push_back(std::move(f));
            peer.ackDirty = false;
            peer.lastAckSentMs = now;
        }

        // Retransmit unacked frames whose timer expired
        for (auto& f : peer.inFlight) {
            if (f.acked) continue;
            if (now - f.lastSentMs >= kRetransmitMs) {
                // Refresh piggybacked ACK fields (bytes 8..15)
                uint32_t a = peer.highestRecvSeq;
                uint32_t ab = peer.recvAckBits;
                for (int i = 0; i < 4; ++i) f.packet[8 + i] = static_cast<uint8_t>((a >> (i * 8)) & 0xFF);
                for (int i = 0; i < 4; ++i) f.packet[12 + i] = static_cast<uint8_t>((ab >> (i * 8)) & 0xFF);
                sendRaw(t, peer.addr, f.packet.data(), f.packet.size());
                f.lastSentMs = now;
                peer.ackDirty = false;
                peer.lastAckSentMs = now;
            }
        }

        // Send standalone ACK if needed
        if (peer.ackDirty && (now - peer.lastAckSentMs >= 5)) {
            std::vector<uint8_t> pkt;
            wrU8(pkt, kMagic0);
            wrU8(pkt, kMagic1);
            wrU8(pkt, PKT_ACK);
            wrU32(pkt, peer.highestRecvSeq);
            wrU32(pkt, peer.recvAckBits);
            sendRaw(t, peer.addr, pkt.data(), pkt.size());
            peer.ackDirty = false;
            peer.lastAckSentMs = now;
        }
    }

    void deliverInOrder(bool forServer, PeerLink& peer, uint8_t channel, uint8_t fragFlags, const std::vector<uint8_t>& chunk) {
        if ((fragFlags & FRAG_FIRST) && (fragFlags & FRAG_LAST)) {
            // Fast path: single-chunk message
            std::lock_guard<std::mutex> lk(mutex);
            QueuedPacket qp{peer.steamId, channel, chunk};
            if (forServer) serverInbox.push_back(std::move(qp));
            else clientInbox.push_back(std::move(qp));
            return;
        }

        auto& buf = peer.reassembly[channel];
        if (fragFlags & FRAG_FIRST) {
            buf.clear();
        }
        if (buf.size() + chunk.size() <= kMaxReassembled) {
            buf.insert(buf.end(), chunk.begin(), chunk.end());
        } else {
            logMsg("WARNING: reassembly overflow on ch=%d from=%llu, dropping", channel, peer.steamId);
            buf.clear();
            return;
        }
        if (fragFlags & FRAG_LAST) {
            std::vector<uint8_t> complete = std::move(buf);
            buf.clear();
            std::lock_guard<std::mutex> lk(mutex);
            QueuedPacket qp{peer.steamId, channel, std::move(complete)};
            if (forServer) serverInbox.push_back(std::move(qp));
            else clientInbox.push_back(std::move(qp));
        }
    }

    void handleRelPacket(bool forServer, PeerLink& peer, Reader& r) {
        uint8_t channel = r.u8();
        uint32_t seq = r.u32();
        uint32_t ack = r.u32();
        uint32_t ackBits = r.u32();
        uint8_t fragFlags = r.u8();
        if (!r.ok || seq == 0) return;

        processAck(peer, ack, ackBits);
        updateAckWindow(peer, seq);

        int32_t diff = static_cast<int32_t>(seq - peer.recvExpectedSeq);
        if (diff < 0) {
            return; // duplicate
        }
        if (diff > 512) {
            return; // way out of window
        }

        std::vector<uint8_t> chunk(r.p + r.at, r.p + r.n);
        if (seq == peer.recvExpectedSeq) {
            deliverInOrder(forServer, peer, channel, fragFlags, chunk);
            peer.recvExpectedSeq++;
            if (peer.recvExpectedSeq == 0) peer.recvExpectedSeq = 1;
            while (true) {
                auto it = peer.reorderBuf.find(peer.recvExpectedSeq);
                if (it == peer.reorderBuf.end()) break;
                RelInFrame f = std::move(it->second);
                peer.reorderBuf.erase(it);
                deliverInOrder(forServer, peer, f.channel, f.fragFlags, f.chunk);
                peer.recvExpectedSeq++;
                if (peer.recvExpectedSeq == 0) peer.recvExpectedSeq = 1;
            }
        } else {
            peer.reorderBuf[seq] = RelInFrame{channel, fragFlags, std::move(chunk)};
        }
    }

    void sendHello(renet_purr_handle* t, const renet_purr_addr& to) {
        uint64_t uid = 0;
        std::string nm;
        {
            std::lock_guard<std::mutex> lk(mutex);
            uid = localUserSteamId;
            nm = localName;
        }
        std::vector<uint8_t> pkt;
        wrU8(pkt, kMagic0);
        wrU8(pkt, kMagic1);
        wrU8(pkt, PKT_HELLO);
        wrU16(pkt, kProtoVersion);
        wrU64(pkt, uid);
        wrStr(pkt, nm, 64);
        sendRaw(t, to, pkt.data(), pkt.size());
    }

    void sendWelcome(renet_purr_handle* t, const renet_purr_addr& to) {
        uint64_t lid = 0, sid = 0, hid = 0;
        std::string lname, lvname;
        {
            std::lock_guard<std::mutex> lk(mutex);
            lid = hostLobbyId;
            sid = hostServerId;
            hid = localUserSteamId;
            lname = hostLobbyName;
            auto it = hostLobbyData.find("levelname");
            if (it != hostLobbyData.end()) lvname = it->second;
        }
        std::vector<uint8_t> pkt;
        wrU8(pkt, kMagic0);
        wrU8(pkt, kMagic1);
        wrU8(pkt, PKT_WELCOME);
        wrU16(pkt, kProtoVersion);
        wrU64(pkt, lid);
        wrU64(pkt, sid);
        wrU64(pkt, hid);
        wrStr(pkt, lname, 128);
        wrStr(pkt, lvname, 64);
        sendRaw(t, to, pkt.data(), pkt.size());
    }

    void broadcastPeerList(renet_purr_handle* t) {
        std::vector<uint8_t> pkt;
        wrU8(pkt, kMagic0);
        wrU8(pkt, kMagic1);
        wrU8(pkt, PKT_PEER_LIST);

        std::vector<std::pair<uint64_t, std::string>> members;
        std::vector<std::pair<std::string, std::string>> meta;
        {
            std::lock_guard<std::mutex> lk(mutex);
            if (!hostMetaActive) return;
            members.push_back({localUserSteamId, localName});
            for (const auto& kv : serverPeers) {
                if (kv.first == localUserSteamId) continue;
                members.push_back({kv.first, kv.second.name});
            }
            for (const auto& kv : hostLobbyData) {
                meta.push_back(kv);
            }
        }
        wrU8(pkt, static_cast<uint8_t>(std::min<size_t>(members.size(), 16)));
        for (size_t i = 0; i < std::min<size_t>(members.size(), 16); ++i) {
            wrU64(pkt, members[i].first);
            wrStr(pkt, members[i].second, 64);
        }
        wrU8(pkt, static_cast<uint8_t>(std::min<size_t>(meta.size(), 24)));
        for (size_t i = 0; i < std::min<size_t>(meta.size(), 24); ++i) {
            wrStr(pkt, meta[i].first, 48);
            wrStr16(pkt, meta[i].second, 256);
        }
        // Ensure packet stays within MTU
        if (pkt.size() > 1140) return;

        for (const auto& kv : serverPeers) {
            sendRaw(t, kv.second.addr, pkt.data(), pkt.size());
        }
    }

    void sendPing(renet_purr_handle* t, const renet_purr_addr& to, uint64_t now) {
        std::vector<uint8_t> pkt;
        wrU8(pkt, kMagic0);
        wrU8(pkt, kMagic1);
        wrU8(pkt, PKT_PING);
        wrU64(pkt, now);
        sendRaw(t, to, pkt.data(), pkt.size());
    }

    void sendPong(renet_purr_handle* t, const renet_purr_addr& to, uint64_t ts) {
        std::vector<uint8_t> pkt;
        wrU8(pkt, kMagic0);
        wrU8(pkt, kMagic1);
        wrU8(pkt, PKT_PONG);
        wrU64(pkt, ts);
        sendRaw(t, to, pkt.data(), pkt.size());
    }

    void sendBye(renet_purr_handle* t, const renet_purr_addr& to) {
        std::vector<uint8_t> pkt;
        wrU8(pkt, kMagic0);
        wrU8(pkt, kMagic1);
        wrU8(pkt, PKT_BYE);
        sendRaw(t, to, pkt.data(), pkt.size());
    }

    void publishStatusSnapshot() {
        std::lock_guard<std::mutex> lk(mutex);
        snapshotPeers.clear();
        if (hasHostTransport) {
            if (loopbackConnected) {
                PeerInfo pi{};
                pi.steamId = localUserSteamId;
                pi.name = localName + " (Host)";
                pi.rttMs = 0;
                pi.viaRoom = false;
                pi.isLoopback = true;
                pi.addrText = "loopback";
                snapshotPeers.push_back(std::move(pi));
            }
            for (const auto& kv : serverPeers) {
                PeerInfo pi{};
                pi.steamId = kv.second.steamId;
                pi.name = kv.second.name;
                pi.rttMs = kv.second.rttMs;
                pi.viaRoom = kv.second.viaRoom;
                pi.isLoopback = false;
                pi.addrText = formatAddr(kv.second.addr);
                snapshotPeers.push_back(std::move(pi));
            }
        } else if (hasClientTransport && clientLinkActive) {
            PeerInfo pi{};
            pi.steamId = clientServerId;
            pi.name = "Servidor";
            pi.rttMs = clientLink.rttMs;
            pi.viaRoom = clientLink.viaRoom;
            pi.isServer = true;
            pi.addrText = clientTargetAddrText;
            snapshotPeers.push_back(std::move(pi));
            clientPingMs = clientLink.rttMs;
        }
    }

    void closeHostTransportInternal() {
        if (!hasHostTransport) return;
        for (const auto& kv : serverPeers) {
            sendBye(hostTransport, kv.second.addr);
        }
        renet_purr_end(hostTransport);
        renet_purr_close(hostTransport);
        hostTransport = nullptr;
        hasHostTransport = false;
        serverPeers.clear();
        serverAddrToPeer.clear();

        std::lock_guard<std::mutex> lk(mutex);
        activeRoomCode.clear();
        udpActive = false;
        roomActive = false;
        activeUdpPort = 0;
        loopbackConnected = false;
        if (!hasClientTransport) {
            state = TransportState::Idle;
            statusText = "Desconectado";
        }
    }

    void closeClientTransportInternal(bool notifyFail, const std::string& reason) {
        if (hasClientTransport) {
            if (clientLinkActive) {
                sendBye(clientTransport, clientLink.addr);
            }
            renet_purr_close(clientTransport);
            clientTransport = nullptr;
            hasClientTransport = false;
        }
        clientLinkActive = false;
        clientLink = {};
        welcomeReceived = false;
        pendingRoomCode.clear();
        clientTargetAddrText.clear();

        TransportCallbacks cpy;
        uint64_t sid = 0;
        {
            std::lock_guard<std::mutex> lk(mutex);
            sid = clientServerId;
            clientPingMs = 0;
            clientMembers.clear();
            clientLobbyData.clear();
            if (!hasHostTransport) {
                state = reason.empty() ? TransportState::Idle : TransportState::Failed;
                lastError = reason;
                statusText = reason.empty() ? "Desconectado" : reason;
            }
            cpy = cb;
        }
        if (notifyFail && cpy.onClientWelcome && !reason.empty()) {
            cpy.onClientWelcome(0, 0, 0, {}, {}, false, reason);
        }
        if (notifyFail && cpy.onPeerConnectFail && sid != 0) {
            cpy.onPeerConnectFail(sid, 4);
        }
    }

    void execCommand(const Command& cmd) {
        switch (cmd.type) {
            case CmdType::StartHost: {
                closeClientTransportInternal(false, {});
                closeHostTransportInternal();
                ensureWsa();

                std::string relay = cmd.relayUrl.empty() ? "https://purrtransport.purrservers.com" : cmd.relayUrl;
                renet_purr_set_relay(relay.c_str());
                renet_purr_set_project_key(cmd.projectKey.empty() ? nullptr : cmd.projectKey.c_str());
                renet_purr_room_want(nullptr);

                renet_purr_handle* t = nullptr;
                bool ok = false;
                bool useUdp = false;
                bool useRoom = false;

                if (cmd.mode == Mode::LocalOnly) {
                    t = renet_purr_open_udp(cmd.udpPort);
                    ok = (t != nullptr);
                    useUdp = ok;
                } else if (cmd.mode == Mode::PurrNetOnly) {
                    t = renet_purr_open_room_host();
                    ok = (t != nullptr);
                    useRoom = ok;
                } else {
                    // Hybrid: try both UDP and PurrNet Room simultaneously!
                    t = renet_purr_open_host_hybrid(cmd.udpPort);
                    ok = (t != nullptr);
                    useUdp = ok;
                    useRoom = ok;
                }

                if (!ok) {
                    std::string why = renet_purr_room_why() ? renet_purr_room_why() : "";
                    if (why.empty()) why = "Falha ao abrir porta UDP " + std::to_string(cmd.udpPort);
                    logMsg("ERROR startHost failed: %s", why.c_str());
                    std::lock_guard<std::mutex> lk(mutex);
                    state = TransportState::Failed;
                    lastError = why;
                    statusText = "Erro: " + why;
                    return;
                }

                hostTransport = t;
                hasHostTransport = true;
                lastBeaconMs = 0;

                char rcode[32]{};
                if (useRoom) renet_purr_room_code(rcode, sizeof(rcode));
                std::string lanIp = detectLocalLanIp();

                {
                    std::lock_guard<std::mutex> lk(mutex);
                    hostLobbyId = cmd.lobbySteamId;
                    hostServerId = cmd.serverSteamId;
                    hostLobbyName = cmd.lobbyName;
                    localLanIp = lanIp;
                    activeUdpPort = useUdp ? cmd.udpPort : 0;
                    udpActive = useUdp;
                    roomActive = useRoom;
                    activeRoomCode = rcode;
                    activeRelayUrl = relay;
                    state = TransportState::Hosting;
                    lastError.clear();
                    statusText = useRoom && rcode[0]
                        ? ("Hospedando | Sala: " + std::string(rcode))
                        : ("Hospedando Local :" + std::to_string(cmd.udpPort));
                }

                logMsg("Host transport started: mode=%s udp=%d port=%u room=%d code='%s' lanIp=%s relay=%s",
                       modeToString(cmd.mode), useUdp ? 1 : 0, cmd.udpPort, useRoom ? 1 : 0,
                       rcode, lanIp.c_str(), relay.c_str());
                break;
            }
            case CmdType::StopHost:
                closeHostTransportInternal();
                logMsg("Host transport stopped");
                break;

            case CmdType::ConnectRoom: {
                closeHostTransportInternal();
                closeClientTransportInternal(false, {});
                ensureWsa();

                std::string code = cmd.target;
                code.erase(std::remove_if(code.begin(), code.end(), [](unsigned char c) { return c == ' ' || c == '-'; }), code.end());
                for (auto& c : code) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

                std::string relay = cmd.relayUrl.empty() ? "https://purrtransport.purrservers.com" : cmd.relayUrl;
                renet_purr_set_relay(relay.c_str());
                renet_purr_set_project_key(cmd.projectKey.empty() ? nullptr : cmd.projectKey.c_str());

                renet_purr_addr saddr{};
                renet_purr_handle* t = renet_purr_open_room_join(code.c_str(), &saddr);
                if (!t) {
                    std::string why = renet_purr_room_why() ? renet_purr_room_why() : "Falha ao entrar na sala PurrNet";
                    logMsg("ERROR connectRoom('%s') failed: %s", code.c_str(), why.c_str());
                    closeClientTransportInternal(true, why);
                    return;
                }

                clientTransport = t;
                hasClientTransport = true;
                clientServerAddr = saddr;
                clientLink = {};
                clientLink.addr = saddr;
                clientLink.viaRoom = true;
                clientLink.isServer = true;
                clientLink.lastHeardMs = nowMs();
                clientLinkActive = true;
                welcomeReceived = false;
                pendingRoomCode = code;
                clientTargetAddrText = "Sala " + code;
                connectStartMs = nowMs();
                lastHelloMs = 0;

                {
                    std::lock_guard<std::mutex> lk(mutex);
                    activeRoomCode = code;
                    activeRelayUrl = relay;
                    roomActive = true;
                    udpActive = false;
                    state = TransportState::ClientConnecting;
                    lastError.clear();
                    statusText = "Conectando na sala " + code + "...";
                }
                logMsg("Connecting via PurrNet room '%s' (relay=%s)", code.c_str(), relay.c_str());
                break;
            }
            case CmdType::ConnectIp: {
                closeHostTransportInternal();
                closeClientTransportInternal(false, {});
                ensureWsa();

                renet_purr_addr saddr{};
                if (!renet_purr_resolve(cmd.target.c_str(), cmd.udpPort, &saddr)) {
                    std::string why = "Endereco invalido: " + cmd.target;
                    logMsg("ERROR connectIp('%s'): resolve failed", cmd.target.c_str());
                    closeClientTransportInternal(true, why);
                    return;
                }

                renet_purr_handle* t = renet_purr_open_udp(0);
                if (!t) {
                    std::string why = "Falha ao abrir socket UDP local";
                    logMsg("ERROR connectIp('%s'): udp_open failed", cmd.target.c_str());
                    closeClientTransportInternal(true, why);
                    return;
                }

                clientTransport = t;
                hasClientTransport = true;
                clientServerAddr = saddr;
                clientLink = {};
                clientLink.addr = saddr;
                clientLink.viaRoom = false;
                clientLink.isServer = true;
                clientLink.lastHeardMs = nowMs();
                clientLinkActive = true;
                welcomeReceived = false;
                clientTargetAddrText = formatAddr(saddr);
                connectStartMs = nowMs();
                lastHelloMs = 0;

                {
                    std::lock_guard<std::mutex> lk(mutex);
                    activeRoomCode.clear();
                    roomActive = false;
                    udpActive = true;
                    state = TransportState::ClientConnecting;
                    lastError.clear();
                    statusText = "Conectando em " + clientTargetAddrText + "...";
                }
                logMsg("Connecting via Direct UDP to %s", clientTargetAddrText.c_str());
                break;
            }
            case CmdType::DisconnectClient:
                closeClientTransportInternal(false, {});
                logMsg("Client transport disconnected");
                break;
        }
    }

    void processOutgoing() {
        std::deque<OutgoingReq> local;
        {
            std::lock_guard<std::mutex> lk(mutex);
            local.swap(outgoing);
        }
        uint64_t now = nowMs();
        for (auto& req : local) {
            uint64_t localId = 0;
            uint64_t hostSrvId = 0;
            {
                std::lock_guard<std::mutex> lk(mutex);
                localId = localUserSteamId;
                hostSrvId = hostServerId;
            }

            // In-process loopback fast-path!
            if (hasHostTransport && req.fromServer && req.toSteamId == localId) {
                std::lock_guard<std::mutex> lk(mutex);
                loopbackConnected = true;
                clientInbox.push_back(QueuedPacket{hostSrvId, req.channel, std::move(req.payload)});
                continue;
            }
            if (hasHostTransport && !req.fromServer && req.toSteamId == hostSrvId) {
                std::lock_guard<std::mutex> lk(mutex);
                loopbackConnected = true;
                serverInbox.push_back(QueuedPacket{localId, req.channel, std::move(req.payload)});
                continue;
            }

            if (req.fromServer && hasHostTransport) {
                auto it = serverPeers.find(req.toSteamId);
                if (it == serverPeers.end()) continue;
                PeerLink& peer = it->second;
                if (req.reliable || req.payload.size() > kMaxUnrelPayload) {
                    enqueueReliableMessage(peer, static_cast<uint8_t>(req.channel), req.payload.data(), req.payload.size());
                    flushPeerSend(hostTransport, peer, now);
                } else {
                    std::vector<uint8_t> pkt;
                    pkt.reserve(4 + req.payload.size());
                    wrU8(pkt, kMagic0);
                    wrU8(pkt, kMagic1);
                    wrU8(pkt, PKT_UNREL);
                    wrU8(pkt, static_cast<uint8_t>(req.channel));
                    pkt.insert(pkt.end(), req.payload.begin(), req.payload.end());
                    sendRaw(hostTransport, peer.addr, pkt.data(), pkt.size());
                }
            } else if (!req.fromServer && hasClientTransport && clientLinkActive) {
                PeerLink& peer = clientLink;
                if (req.reliable || req.payload.size() > kMaxUnrelPayload) {
                    enqueueReliableMessage(peer, static_cast<uint8_t>(req.channel), req.payload.data(), req.payload.size());
                    flushPeerSend(clientTransport, peer, now);
                } else {
                    std::vector<uint8_t> pkt;
                    pkt.reserve(4 + req.payload.size());
                    wrU8(pkt, kMagic0);
                    wrU8(pkt, kMagic1);
                    wrU8(pkt, PKT_UNREL);
                    wrU8(pkt, static_cast<uint8_t>(req.channel));
                    pkt.insert(pkt.end(), req.payload.begin(), req.payload.end());
                    sendRaw(clientTransport, peer.addr, pkt.data(), pkt.size());
                }
            }
        }
    }

    void pumpHost(uint64_t now) {
        if (!hasHostTransport) return;

        // Poll PurrNet room code updates (PurrLay may update it if taken during probe)
        if (roomActive) {
            char rcode[32]{};
            renet_purr_room_code(rcode, sizeof(rcode));
            const char* why = renet_purr_room_why();
            std::lock_guard<std::mutex> lk(mutex);
            if (rcode[0] && activeRoomCode != rcode) {
                activeRoomCode = rcode;
                statusText = "Hospedando | Sala: " + activeRoomCode;
                logMsg("PurrNet room code updated: %s", activeRoomCode.c_str());
            } else if (!rcode[0] && why && why[0] && activeRoomCode.empty()) {
                lastError = why;
                statusText = udpActive
                    ? ("Local :" + std::to_string(activeUdpPort) + " (Relay offline)")
                    : ("Erro PurrNet: " + std::string(why));
            }
        }

        uint8_t buf[2048]{};
        for (int i = 0; i < 256; ++i) {
            renet_purr_addr from{};
            uint32_t got = renet_purr_receive(hostTransport, &from, buf, sizeof(buf));
            if (got == 0) break;
            if (got < 3 || buf[0] != kMagic0 || buf[1] != kMagic1) continue;

            Reader r{buf, got, 2, true};
            uint8_t type = r.u8();
            AddrKey ak{from};

            if (type == PKT_HELLO) {
                uint16_t ver = r.u16();
                uint64_t peerId = r.u64();
                std::string pname = r.str();
                if (!r.ok || ver != kProtoVersion || peerId == 0) continue;

                bool isNew = false;
                auto it = serverPeers.find(peerId);
                if (it == serverPeers.end()) {
                    PeerLink pl{};
                    pl.steamId = peerId;
                    pl.name = pname.empty() ? "Jogador" : pname;
                    pl.addr = from;
                    pl.viaRoom = isRoomAddr(from);
                    pl.lastHeardMs = now;
                    pl.lastPingMs = now;
                    serverPeers[peerId] = std::move(pl);
                    isNew = true;
                } else {
                    it->second.addr = from;
                    it->second.viaRoom = isRoomAddr(from);
                    it->second.name = pname.empty() ? it->second.name : pname;
                    it->second.lastHeardMs = now;
                }
                serverAddrToPeer[ak] = peerId;
                sendWelcome(hostTransport, from);
                broadcastPeerList(hostTransport);
                if (isNew) {
                    logMsg("Host accepted peer %llu ('%s') via %s (%s)",
                           peerId, pname.c_str(), isRoomAddr(from) ? "PurrNet Room" : "Direct UDP",
                           formatAddr(from).c_str());
                    TransportCallbacks cpy;
                    { std::lock_guard<std::mutex> lk(mutex); cpy = cb; }
                    if (cpy.onPeerRequest) cpy.onPeerRequest(peerId);
                }
                continue;
            }

            auto mapIt = serverAddrToPeer.find(ak);
            if (mapIt == serverAddrToPeer.end()) continue;
            auto pit = serverPeers.find(mapIt->second);
            if (pit == serverPeers.end()) continue;
            PeerLink& peer = pit->second;
            peer.lastHeardMs = now;

            switch (type) {
                case PKT_UNREL: {
                    uint8_t ch = r.u8();
                    if (!r.ok) break;
                    std::vector<uint8_t> payload(r.p + r.at, r.p + r.n);
                    std::lock_guard<std::mutex> lk(mutex);
                    serverInbox.push_back(QueuedPacket{peer.steamId, ch, std::move(payload)});
                    break;
                }
                case PKT_REL:
                    handleRelPacket(true, peer, r);
                    break;
                case PKT_ACK: {
                    uint32_t ack = r.u32();
                    uint32_t ab = r.u32();
                    if (r.ok) processAck(peer, ack, ab);
                    break;
                }
                case PKT_PING: {
                    uint64_t ts = r.u64();
                    if (r.ok) sendPong(hostTransport, from, ts);
                    break;
                }
                case PKT_PONG: {
                    uint64_t ts = r.u64();
                    if (r.ok && now >= ts) peer.rttMs = static_cast<int>(now - ts);
                    break;
                }
                case PKT_BYE: {
                    uint64_t pid = peer.steamId;
                    logMsg("Peer %llu sent BYE", pid);
                    serverAddrToPeer.erase(ak);
                    serverPeers.erase(pit);
                    broadcastPeerList(hostTransport);
                    TransportCallbacks cpy;
                    { std::lock_guard<std::mutex> lk(mutex); cpy = cb; }
                    if (cpy.onPeerConnectFail) cpy.onPeerConnectFail(pid, 4);
                    break;
                }
            }
        }

        // Periodic flush, pings, and timeouts
        std::vector<uint64_t> timedOut;
        for (auto& kv : serverPeers) {
            PeerLink& peer = kv.second;
            flushPeerSend(hostTransport, peer, now);
            if (now - peer.lastPingMs >= kPingEveryMs) {
                sendPing(hostTransport, peer.addr, now);
                peer.lastPingMs = now;
            }
            if (now - peer.lastHeardMs >= kPeerTimeoutMs) {
                timedOut.push_back(kv.first);
            }
        }
        for (uint64_t pid : timedOut) {
            auto it = serverPeers.find(pid);
            if (it != serverPeers.end()) {
                logMsg("Peer %llu timed out", pid);
                serverAddrToPeer.erase(AddrKey{it->second.addr});
                serverPeers.erase(it);
                broadcastPeerList(hostTransport);
                TransportCallbacks cpy;
                { std::lock_guard<std::mutex> lk(mutex); cpy = cb; }
                if (cpy.onPeerConnectFail) cpy.onPeerConnectFail(pid, 4);
            }
        }

        if (now - lastPeerListMs >= 2000 && !serverPeers.empty()) {
            broadcastPeerList(hostTransport);
            lastPeerListMs = now;
        }
    }

    void pumpClient(uint64_t now) {
        if (!hasClientTransport || !clientLinkActive) return;

        if (clientLink.viaRoom && !welcomeReceived && renet_purr_room_failed()) {
            std::string why = renet_purr_room_why() ? renet_purr_room_why() : "Sala PurrNet nao encontrada";
            logMsg("PurrNet room join failed: %s", why.c_str());
            closeClientTransportInternal(true, why);
            return;
        }

        if (!welcomeReceived) {
            if (now - connectStartMs >= kConnectWaitMs) {
                std::string why = clientLink.viaRoom
                    ? ("Timeout conectando na sala PurrNet " + pendingRoomCode)
                    : ("Timeout conectando em " + clientTargetAddrText);
                logMsg("%s", why.c_str());
                closeClientTransportInternal(true, why);
                return;
            }
            if (now - lastHelloMs >= kHelloEveryMs) {
                sendHello(clientTransport, clientLink.addr);
                lastHelloMs = now;
            }
        }

        uint8_t buf[2048]{};
        for (int i = 0; i < 256; ++i) {
            renet_purr_addr from{};
            uint32_t got = renet_purr_receive(clientTransport, &from, buf, sizeof(buf));
            if (got == 0) break;
            if (got < 3 || buf[0] != kMagic0 || buf[1] != kMagic1) continue;

            Reader r{buf, got, 2, true};
            uint8_t type = r.u8();
            clientLink.lastHeardMs = now;

            switch (type) {
                case PKT_WELCOME: {
                    uint16_t ver = r.u16();
                    uint64_t lid = r.u64();
                    uint64_t sid = r.u64();
                    uint64_t hid = r.u64();
                    std::string lname = r.str();
                    std::string lvname = r.str();
                    if (!r.ok || ver != kProtoVersion || lid == 0 || sid == 0) break;

                    bool firstWelcome = !welcomeReceived;
                    welcomeReceived = true;
                    clientLink.steamId = sid;
                    clientLink.lastPingMs = now;

                    TransportCallbacks cpy;
                    {
                        std::lock_guard<std::mutex> lk(mutex);
                        clientLobbyId = lid;
                        clientServerId = sid;
                        clientHostSteamId = hid;
                        clientLobbyData["lobbyname"] = lname;
                        if (!lvname.empty()) clientLobbyData["levelname"] = lvname;
                        state = TransportState::ClientConnected;
                        statusText = clientLink.viaRoom
                            ? ("Conectado | Sala: " + pendingRoomCode)
                            : ("Conectado | " + clientTargetAddrText);
                        cpy = cb;
                    }
                    if (firstWelcome) {
                        logMsg("Client WELCOME received: lobby=%llu server=%llu host=%llu name='%s'",
                               lid, sid, hid, lname.c_str());
                        if (cpy.onClientWelcome) {
                            cpy.onClientWelcome(lid, sid, hid, lname, lvname, true, {});
                        }
                    }
                    break;
                }
                case PKT_PEER_LIST: {
                    uint8_t mcount = r.u8();
                    std::vector<std::pair<uint64_t, std::string>> members;
                    for (uint8_t m = 0; m < mcount; ++m) {
                        uint64_t mid = r.u64();
                        std::string mname = r.str();
                        if (!r.ok) break;
                        members.push_back({mid, mname});
                    }
                    uint8_t kcount = r.u8();
                    std::map<std::string, std::string> meta;
                    for (uint8_t k = 0; k < kcount; ++k) {
                        std::string key = r.str();
                        std::string val = r.str16();
                        if (!r.ok) break;
                        meta[key] = val;
                    }
                    if (!r.ok) break;
                    std::lock_guard<std::mutex> lk(mutex);
                    clientMembers = std::move(members);
                    for (const auto& kv : meta) clientLobbyData[kv.first] = kv.second;
                    break;
                }
                case PKT_UNREL: {
                    uint8_t ch = r.u8();
                    if (!r.ok || !welcomeReceived) break;
                    std::vector<uint8_t> payload(r.p + r.at, r.p + r.n);
                    std::lock_guard<std::mutex> lk(mutex);
                    clientInbox.push_back(QueuedPacket{clientLink.steamId, ch, std::move(payload)});
                    break;
                }
                case PKT_REL:
                    if (welcomeReceived) handleRelPacket(false, clientLink, r);
                    break;
                case PKT_ACK: {
                    uint32_t ack = r.u32();
                    uint32_t ab = r.u32();
                    if (r.ok) processAck(clientLink, ack, ab);
                    break;
                }
                case PKT_PING: {
                    uint64_t ts = r.u64();
                    if (r.ok) sendPong(clientTransport, clientLink.addr, ts);
                    break;
                }
                case PKT_PONG: {
                    uint64_t ts = r.u64();
                    if (r.ok && now >= ts) {
                        clientLink.rttMs = static_cast<int>(now - ts);
                        std::lock_guard<std::mutex> lk(mutex);
                        clientPingMs = clientLink.rttMs;
                    }
                    break;
                }
                case PKT_BYE:
                    logMsg("Server sent BYE");
                    closeClientTransportInternal(true, "O host encerrou a partida.");
                    return;
            }
        }

        if (!hasClientTransport || !clientLinkActive) return;
        flushPeerSend(clientTransport, clientLink, now);
        if (welcomeReceived) {
            if (now - clientLink.lastPingMs >= kPingEveryMs) {
                sendPing(clientTransport, clientLink.addr, now);
                clientLink.lastPingMs = now;
            }
            if (now - clientLink.lastHeardMs >= kPeerTimeoutMs) {
                logMsg("Client connection timed out");
                closeClientTransportInternal(true, "Conexao perdida com o host.");
            }
        }
    }

    void pumpDiscovery(uint64_t now) {
        if (discSock == INVALID_SOCKET) return;

        // Broadcast host beacon every 1s
        if (hasHostTransport && udpActive && (now - lastBeaconMs >= 1000)) {
            lastBeaconMs = now;
            std::vector<uint8_t> b;
            b.insert(b.end(), kBeaconMagic, kBeaconMagic + 6);
            std::string rcode, gv, lv, sname;
            uint64_t lid = 0, sid = 0;
            uint16_t uport = 0;
            int pcount = 1, maxp = 4;
            bool joinable = true;
            {
                std::lock_guard<std::mutex> lk(mutex);
                lid = hostLobbyId;
                sid = hostServerId;
                uport = activeUdpPort;
                sname = hostLobbyName;
                rcode = activeRoomCode;
                maxp = hostMaxPlayers;
                joinable = hostJoinable;
                pcount = 1 + static_cast<int>(serverPeers.size());
                auto itGv = hostLobbyData.find("gameversion");
                if (itGv != hostLobbyData.end()) gv = itGv->second;
                auto itLv = hostLobbyData.find("levelname");
                if (itLv != hostLobbyData.end()) lv = itLv->second;
            }
            if (lid != 0 && uport != 0) {
                wrU64(b, lid);
                wrU64(b, sid);
                wrU16(b, uport);
                wrU8(b, static_cast<uint8_t>(pcount));
                wrU8(b, static_cast<uint8_t>(maxp));
                wrU8(b, joinable ? 1 : 0);
                wrStr(b, sname, 64);
                wrStr(b, gv, 32);
                wrStr(b, lv, 64);
                wrStr(b, rcode, 16);

                uint16_t dport = cfg.discoveryPort;
                // Broadcast on LAN + loopback ports (for same-PC multi-instance testing)
                sockaddr_in dst{};
                dst.sin_family = AF_INET;
                dst.sin_port = htons(dport);
                dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
                sendto(discSock, reinterpret_cast<const char*>(b.data()), static_cast<int>(b.size()), 0,
                       reinterpret_cast<sockaddr*>(&dst), sizeof(dst));

                dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                sendto(discSock, reinterpret_cast<const char*>(b.data()), static_cast<int>(b.size()), 0,
                       reinterpret_cast<sockaddr*>(&dst), sizeof(dst));
                dst.sin_port = htons(static_cast<uint16_t>(dport + 1));
                sendto(discSock, reinterpret_cast<const char*>(b.data()), static_cast<int>(b.size()), 0,
                       reinterpret_cast<sockaddr*>(&dst), sizeof(dst));
            }
        }

        // Receive beacons
        bool updated = false;
        uint8_t buf[1024]{};
        for (int i = 0; i < 32; ++i) {
            sockaddr_in from{};
            int flen = sizeof(from);
            int got = recvfrom(discSock, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                               reinterpret_cast<sockaddr*>(&from), &flen);
            if (got <= 0) break;
            if (got < 24 || memcmp(buf, kBeaconMagic, 6) != 0) continue;

            Reader r{buf, static_cast<size_t>(got), 6, true};
            LobbyEntry e{};
            e.lobbySteamId = r.u64();
            e.serverSteamId = r.u64();
            e.udpPort = r.u16();
            e.playerCount = r.u8();
            e.maxPlayers = r.u8();
            e.joinable = r.u8() != 0;
            e.serverName = r.str();
            e.gameVersion = r.str();
            e.levelName = r.str();
            e.roomCode = r.str();
            e.lastSeenMs = now;
            if (!r.ok || e.lobbySteamId == 0 || e.udpPort == 0) continue;

            char ipBuf[64]{};
            inet_ntop(AF_INET, &from.sin_addr, ipBuf, sizeof(ipBuf));
            e.ip = ipBuf;

            std::lock_guard<std::mutex> lk(mutex);
            if (hasHostTransport && e.lobbySteamId == hostLobbyId) continue; // skip self
            bool found = false;
            for (auto& ex : discoveredLobbies) {
                if (ex.lobbySteamId == e.lobbySteamId) {
                    ex = e;
                    found = true;
                    break;
                }
            }
            if (!found) discoveredLobbies.push_back(std::move(e));
            updated = true;
        }

        // Expire old beacons (> 4s)
        {
            std::lock_guard<std::mutex> lk(mutex);
            size_t before = discoveredLobbies.size();
            discoveredLobbies.erase(
                std::remove_if(discoveredLobbies.begin(), discoveredLobbies.end(),
                               [&](const LobbyEntry& e) { return now - e.lastSeenMs > 4000; }),
                discoveredLobbies.end());
            if (discoveredLobbies.size() != before) updated = true;
        }

        if (updated) {
            TransportCallbacks cpy;
            { std::lock_guard<std::mutex> lk(mutex); cpy = cb; }
            if (cpy.onLobbyListUpdated) cpy.onLobbyListUpdated();
        }
    }

    static DWORD WINAPI pumpThreadProc(LPVOID param) {
        auto* self = static_cast<Impl*>(param);
        self->openDiscoverySocket(self->cfg.discoveryPort);
        while (!self->stopFlag.load()) {
            // Execute pending commands
            std::deque<Command> cmds;
            {
                std::lock_guard<std::mutex> lk(self->mutex);
                cmds.swap(self->commands);
            }
            for (const auto& c : cmds) {
                self->execCommand(c);
            }

            self->processOutgoing();
            uint64_t now = nowMs();
            self->pumpHost(now);
            self->pumpClient(now);
            self->pumpDiscovery(now);
            self->publishStatusSnapshot();

            WaitForSingleObject(self->wakeEvent, 2);
        }
        self->closeClientTransportInternal(false, {});
        self->closeHostTransportInternal();
        self->closeDiscoverySocket();
        return 0;
    }
};

RenetTransport::RenetTransport() : impl_(new Impl()) {}
RenetTransport::~RenetTransport() {
    shutdown();
    delete impl_;
    impl_ = nullptr;
}

void RenetTransport::init(const Config& cfg, const TransportCallbacks& cb) {
    if (impl_->thread) return;
    impl_->cfg = cfg;
    impl_->cb = cb;
    impl_->localName = cfg.playerName;
    impl_->localLanIp = detectLocalLanIp();
    impl_->stopFlag.store(false);
    impl_->wakeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    impl_->thread = CreateThread(nullptr, 0, &Impl::pumpThreadProc, impl_, 0, nullptr);
}

void RenetTransport::shutdown() {
    if (!impl_ || !impl_->thread) return;
    impl_->stopFlag.store(true);
    if (impl_->wakeEvent) SetEvent(impl_->wakeEvent);
    WaitForSingleObject(impl_->thread, 3000);
    CloseHandle(impl_->thread);
    impl_->thread = nullptr;
    if (impl_->wakeEvent) {
        CloseHandle(impl_->wakeEvent);
        impl_->wakeEvent = nullptr;
    }
}

void RenetTransport::updateLocalIdentity(uint64_t userSteamId, const std::string& name) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    impl_->localUserSteamId = userSteamId;
    if (!name.empty()) impl_->localName = name;
}

void RenetTransport::updateServerMetadata(uint64_t lobbySteamId, uint64_t serverSteamId,
                                          const std::string& serverName,
                                          const std::map<std::string, std::string>& lobbyData,
                                          int maxPlayers, bool joinable) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    impl_->hostMetaActive = true;
    impl_->hostLobbyId = lobbySteamId;
    impl_->hostServerId = serverSteamId;
    if (!serverName.empty()) impl_->hostLobbyName = serverName;
    impl_->hostLobbyData = lobbyData;
    if (maxPlayers > 0) impl_->hostMaxPlayers = maxPlayers;
    impl_->hostJoinable = joinable;
}

void RenetTransport::clearServerMetadata() {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    impl_->hostMetaActive = false;
    impl_->hostLobbyData.clear();
}

bool RenetTransport::startHost(Mode mode, uint16_t udpPort, const std::string& relayUrl, const std::string& projectKey,
                               uint64_t lobbySteamId, uint64_t serverSteamId, const std::string& lobbyName) {
    Command c{};
    c.type = CmdType::StartHost;
    c.mode = mode;
    c.udpPort = udpPort;
    c.relayUrl = relayUrl;
    c.projectKey = projectKey;
    c.lobbySteamId = lobbySteamId;
    c.serverSteamId = serverSteamId;
    c.lobbyName = lobbyName;
    {
        std::lock_guard<std::mutex> lk(impl_->mutex);
        impl_->state = TransportState::HostingStarting;
        impl_->statusText = "Iniciando host...";
        impl_->hostLobbyId = lobbySteamId;
        impl_->hostServerId = serverSteamId;
        impl_->hostLobbyName = lobbyName;
        impl_->commands.push_back(std::move(c));
    }
    if (impl_->wakeEvent) SetEvent(impl_->wakeEvent);
    return true;
}

void RenetTransport::stopHost() {
    Command c{};
    c.type = CmdType::StopHost;
    {
        std::lock_guard<std::mutex> lk(impl_->mutex);
        impl_->commands.push_back(std::move(c));
    }
    if (impl_->wakeEvent) SetEvent(impl_->wakeEvent);
}

bool RenetTransport::connectRoom(const std::string& roomCode, const std::string& relayUrl, const std::string& projectKey) {
    Command c{};
    c.type = CmdType::ConnectRoom;
    c.target = roomCode;
    c.relayUrl = relayUrl;
    c.projectKey = projectKey;
    {
        std::lock_guard<std::mutex> lk(impl_->mutex);
        impl_->state = TransportState::ClientConnecting;
        impl_->statusText = "Conectando na sala " + roomCode + "...";
        impl_->commands.push_back(std::move(c));
    }
    if (impl_->wakeEvent) SetEvent(impl_->wakeEvent);
    return true;
}

bool RenetTransport::connectDirectIp(const std::string& ipPort, uint16_t defaultPort) {
    Command c{};
    c.type = CmdType::ConnectIp;
    c.target = ipPort;
    c.udpPort = defaultPort;
    {
        std::lock_guard<std::mutex> lk(impl_->mutex);
        impl_->state = TransportState::ClientConnecting;
        impl_->statusText = "Conectando em " + ipPort + "...";
        impl_->commands.push_back(std::move(c));
    }
    if (impl_->wakeEvent) SetEvent(impl_->wakeEvent);
    return true;
}

void RenetTransport::disconnectClient() {
    Command c{};
    c.type = CmdType::DisconnectClient;
    {
        std::lock_guard<std::mutex> lk(impl_->mutex);
        impl_->commands.push_back(std::move(c));
    }
    if (impl_->wakeEvent) SetEvent(impl_->wakeEvent);
}

bool RenetTransport::sendP2P(bool fromServer, uint64_t toSteamId, const void* data, uint32_t size, int sendType, int channel) {
    if (!data && size > 0) return false;
    bool reliable = (sendType == 2 || sendType == 3); // k_EP2PSendReliable / ReliableWithBuffering

    OutgoingReq req{};
    req.fromServer = fromServer;
    req.toSteamId = toSteamId;
    req.channel = channel;
    req.reliable = reliable;
    if (size > 0) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        req.payload.assign(bytes, bytes + size);
    }

    // Fast-path loopback right here to avoid 1-tick wakeup latency for host's own client!
    {
        std::lock_guard<std::mutex> lk(impl_->mutex);
        if (impl_->hasHostTransport && fromServer && toSteamId == impl_->localUserSteamId) {
            impl_->loopbackConnected = true;
            impl_->clientInbox.push_back(QueuedPacket{impl_->hostServerId, channel, std::move(req.payload)});
            return true;
        }
        if (impl_->hasHostTransport && !fromServer && toSteamId == impl_->hostServerId) {
            impl_->loopbackConnected = true;
            impl_->serverInbox.push_back(QueuedPacket{impl_->localUserSteamId, channel, std::move(req.payload)});
            return true;
        }
        impl_->outgoing.push_back(std::move(req));
    }
    if (impl_->wakeEvent) SetEvent(impl_->wakeEvent);
    return true;
}

bool RenetTransport::isP2PAvailable(bool forServer, uint32_t* outSize, int channel) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    const auto& q = forServer ? impl_->serverInbox : impl_->clientInbox;
    for (const auto& qp : q) {
        if (qp.channel == channel) {
            if (outSize) *outSize = static_cast<uint32_t>(qp.payload.size());
            return true;
        }
    }
    if (outSize) *outSize = 0;
    return false;
}

bool RenetTransport::readP2P(bool forServer, void* dest, uint32_t destSize, uint32_t* outSize, uint64_t* outRemoteId, int channel) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    auto& q = forServer ? impl_->serverInbox : impl_->clientInbox;
    for (auto it = q.begin(); it != q.end(); ++it) {
        if (it->channel == channel) {
            uint32_t copyLen = std::min<uint32_t>(destSize, static_cast<uint32_t>(it->payload.size()));
            if (dest && copyLen > 0) memcpy(dest, it->payload.data(), copyLen);
            if (outSize) *outSize = copyLen;
            if (outRemoteId) *outRemoteId = it->remoteSteamId;
            q.erase(it);
            return true;
        }
    }
    if (outSize) *outSize = 0;
    return false;
}

void RenetTransport::acceptP2PSession(bool /*fromServer*/, uint64_t /*remoteSteamId*/) {
    // Sessions are implicitly accepted upon HELLO/WELCOME.
}

bool RenetTransport::closeP2PSession(bool fromServer, uint64_t remoteSteamId) {
    if (!fromServer) {
        std::lock_guard<std::mutex> lk(impl_->mutex);
        if (impl_->hasHostTransport && remoteSteamId == impl_->hostServerId) {
            impl_->loopbackConnected = false;
            return true;
        }
    }
    return true;
}

bool RenetTransport::getP2PSessionState(bool fromServer, uint64_t remoteSteamId,
                                        bool* active, bool* connecting, bool* usingRelay,
                                        uint32_t* remoteIpHostOrder, uint16_t* remotePort,
                                        int32_t* queuedBytes, int32_t* queuedPackets) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    bool isAct = false, isConn = false, isRel = false;
    uint32_t ip = 0x7F000001u;
    uint16_t port = impl_->activeUdpPort ? impl_->activeUdpPort : 7777;

    if (fromServer && remoteSteamId == impl_->localUserSteamId) {
        isAct = true;
    } else if (!fromServer && impl_->hasHostTransport && remoteSteamId == impl_->hostServerId) {
        isAct = true;
    } else if (fromServer) {
        for (const auto& p : impl_->snapshotPeers) {
            if (p.steamId == remoteSteamId) {
                isAct = true;
                isRel = p.viaRoom;
                break;
            }
        }
    } else {
        if (impl_->state == TransportState::ClientConnected) {
            isAct = true;
            isRel = impl_->roomActive;
        } else if (impl_->state == TransportState::ClientConnecting) {
            isConn = true;
            isRel = impl_->roomActive;
        }
    }

    if (active) *active = isAct;
    if (connecting) *connecting = isConn;
    if (usingRelay) *usingRelay = isRel;
    if (remoteIpHostOrder) *remoteIpHostOrder = ip;
    if (remotePort) *remotePort = port;
    if (queuedBytes) *queuedBytes = 0;
    if (queuedPackets) *queuedPackets = 0;
    return isAct || isConn;
}

std::string RenetTransport::getLobbyData(uint64_t lobbyId, const std::string& key) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    if (impl_->hostMetaActive && lobbyId == impl_->hostLobbyId) {
        auto it = impl_->hostLobbyData.find(key);
        return it != impl_->hostLobbyData.end() ? it->second : std::string{};
    }
    if (lobbyId == impl_->clientLobbyId) {
        auto it = impl_->clientLobbyData.find(key);
        return it != impl_->clientLobbyData.end() ? it->second : std::string{};
    }
    for (const auto& e : impl_->discoveredLobbies) {
        if (e.lobbySteamId == lobbyId) {
            if (key == "lobbyname") return e.serverName;
            if (key == "gameversion") return e.gameVersion;
            if (key == "levelname") return e.levelName;
            if (key == "joinable") return e.joinable ? "1" : "0";
            if (key == "countrycode") return "LAN";
            if (key == "custom_world") return "0";
            if (key == "player_ids") {
                std::ostringstream oss;
                for (int i = 0; i < e.playerCount; ++i) oss << (e.serverSteamId + i) << ",";
                return oss.str();
            }
        }
    }
    return {};
}

std::vector<std::pair<std::string, std::string>> RenetTransport::getAllLobbyData(uint64_t lobbyId) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    std::vector<std::pair<std::string, std::string>> out;
    if (impl_->hostMetaActive && lobbyId == impl_->hostLobbyId) {
        for (const auto& kv : impl_->hostLobbyData) out.push_back(kv);
        return out;
    }
    if (lobbyId == impl_->clientLobbyId) {
        for (const auto& kv : impl_->clientLobbyData) out.push_back(kv);
        return out;
    }
    for (const auto& e : impl_->discoveredLobbies) {
        if (e.lobbySteamId == lobbyId) {
            out.push_back({"lobbyname", e.serverName});
            out.push_back({"gameversion", e.gameVersion});
            out.push_back({"levelname", e.levelName});
            out.push_back({"joinable", e.joinable ? "1" : "0"});
            out.push_back({"countrycode", "LAN"});
            return out;
        }
    }
    return out;
}

std::vector<uint64_t> RenetTransport::getLobbyMembers(uint64_t lobbyId) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    std::vector<uint64_t> out;
    if (impl_->hostMetaActive && lobbyId == impl_->hostLobbyId) {
        out.push_back(impl_->localUserSteamId);
        for (const auto& p : impl_->snapshotPeers) {
            if (!p.isLoopback && p.steamId != impl_->localUserSteamId) out.push_back(p.steamId);
        }
        return out;
    }
    if (lobbyId == impl_->clientLobbyId) {
        for (const auto& m : impl_->clientMembers) out.push_back(m.first);
        if (out.empty() && impl_->localUserSteamId) out.push_back(impl_->localUserSteamId);
        return out;
    }
    for (const auto& e : impl_->discoveredLobbies) {
        if (e.lobbySteamId == lobbyId) {
            for (int i = 0; i < std::max(1, e.playerCount); ++i) out.push_back(e.serverSteamId + i);
            return out;
        }
    }
    return out;
}

std::string RenetTransport::getPeerName(uint64_t steamId) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    if (steamId == impl_->localUserSteamId) return impl_->localName;
    for (const auto& p : impl_->snapshotPeers) {
        if (p.steamId == steamId) return p.name;
    }
    for (const auto& m : impl_->clientMembers) {
        if (m.first == steamId) return m.second;
    }
    return "Vagante";
}

uint64_t RenetTransport::getLobbyOwner(uint64_t lobbyId) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    if (impl_->hostMetaActive && lobbyId == impl_->hostLobbyId) return impl_->localUserSteamId;
    if (lobbyId == impl_->clientLobbyId && impl_->clientHostSteamId) return impl_->clientHostSteamId;
    return impl_->localUserSteamId;
}

bool RenetTransport::getLobbyGameServer(uint64_t lobbyId, uint64_t* outServerId) {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    if (impl_->hostMetaActive && lobbyId == impl_->hostLobbyId && impl_->hostServerId) {
        if (outServerId) *outServerId = impl_->hostServerId;
        return true;
    }
    if (lobbyId == impl_->clientLobbyId && impl_->clientServerId) {
        if (outServerId) *outServerId = impl_->clientServerId;
        return true;
    }
    for (const auto& e : impl_->discoveredLobbies) {
        if (e.lobbySteamId == lobbyId && e.serverSteamId) {
            if (outServerId) *outServerId = e.serverSteamId;
            return true;
        }
    }
    return false;
}

std::vector<LobbyEntry> RenetTransport::getDiscoveredLobbies() {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    return impl_->discoveredLobbies;
}

TransportStatus RenetTransport::getStatus() {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    TransportStatus st{};
    st.state = impl_->state;
    st.roomCode = impl_->activeRoomCode;
    st.localLanIp = impl_->localLanIp;
    st.udpPort = impl_->activeUdpPort;
    st.udpActive = impl_->udpActive;
    st.roomActive = impl_->roomActive;
    st.relayUrl = impl_->activeRelayUrl.empty() ? impl_->cfg.relayUrl : impl_->activeRelayUrl;
    st.error = impl_->lastError;
    st.statusText = impl_->statusText;
    st.lobbySteamId = impl_->hasHostTransport ? impl_->hostLobbyId : impl_->clientLobbyId;
    st.serverSteamId = impl_->hasHostTransport ? impl_->hostServerId : impl_->clientServerId;
    st.hostSteamId = impl_->hasHostTransport ? impl_->localUserSteamId : impl_->clientHostSteamId;
    st.pingMs = impl_->clientPingMs;
    st.peers = impl_->snapshotPeers;
    st.lanLobbies = impl_->discoveredLobbies;
    return st;
}

void RenetTransport::setSimulatedDropPercent(int pct) {
    impl_->simDropPct.store(std::max(0, std::min(100, pct)));
}

// ============================================================================
// Utility helpers
// ============================================================================
std::string detectLocalLanIp() {
    WSADATA w{};
    bool didInit = (WSAStartup(MAKEWORD(2, 2), &w) == 0);
    std::string result = "127.0.0.1";
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s != INVALID_SOCKET) {
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(53);
        inet_pton(AF_INET, "8.8.8.8", &dst.sin_addr);
        if (connect(s, reinterpret_cast<sockaddr*>(&dst), sizeof(dst)) == 0) {
            sockaddr_in local{};
            int len = sizeof(local);
            if (getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0) {
                char ip[64]{};
                if (inet_ntop(AF_INET, &local.sin_addr, ip, sizeof(ip)) && ip[0]) {
                    result = ip;
                }
            }
        }
        closesocket(s);
    }
    if (didInit) WSACleanup();
    return result;
}

bool copyTextToClipboard(const std::string& text) {
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
    if (!mem) { CloseClipboard(); return false; }
    void* ptr = GlobalLock(mem);
    if (!ptr) { GlobalFree(mem); CloseClipboard(); return false; }
    memcpy(ptr, text.c_str(), text.size() + 1);
    GlobalUnlock(mem);
    SetClipboardData(CF_TEXT, mem);
    CloseClipboard();
    return true;
}

std::string readTextFromClipboard() {
    if (!OpenClipboard(nullptr)) return {};
    HANDLE h = GetClipboardData(CF_TEXT);
    if (!h) { CloseClipboard(); return {}; }
    const char* s = static_cast<const char*>(GlobalLock(h));
    std::string out = s ? s : "";
    GlobalUnlock(h);
    CloseClipboard();
    return out;
}

} // namespace renet
