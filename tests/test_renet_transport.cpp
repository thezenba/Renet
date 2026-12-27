#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "renet_config.h"
#include "renet_log.h"
#include "renet_transport.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace renet;

static const char* kRelayUrl = "https://purrtransport.purrservers.com";

static std::vector<uint8_t> makePattern(size_t size, uint8_t seed) {
    std::vector<uint8_t> v(size);
    for (size_t i = 0; i < size; ++i) {
        v[i] = static_cast<uint8_t>((seed + i * 37u + (i >> 3) * 13u) & 0xFFu);
    }
    return v;
}

static bool waitFor(int timeoutMs, const std::function<bool()>& pred) {
    ULONGLONG start = GetTickCount64();
    while (GetTickCount64() - start < static_cast<ULONGLONG>(timeoutMs)) {
        if (pred()) return true;
        Sleep(10);
    }
    return false;
}

static bool readExactPacket(RenetTransport& t, bool forServer, int ch, int timeoutMs,
                            std::vector<uint8_t>& outData, uint64_t& outFrom) {
    outData.clear();
    outFrom = 0;
    return waitFor(timeoutMs, [&]() {
        uint32_t sz = 0;
        if (!t.isP2PAvailable(forServer, &sz, ch)) return false;
        outData.resize(sz);
        uint32_t got = 0;
        if (t.readP2P(forServer, outData.data(), sz, &got, &outFrom, ch)) {
            outData.resize(got);
            return true;
        }
        return false;
    });
}

static int runRoomClientChild(const std::string& code, uint64_t expectedHostSrvId,
                              const std::string& clientName, uint32_t accountId,
                              uint8_t seedOut, uint8_t seedIn) {
    printf("[CHILD] Connecting to PurrNet room '%s' as '%s'...\n", code.c_str(), clientName.c_str());
    fflush(stdout);

    Config cfg{};
    cfg.mode = Mode::PurrNetOnly;
    cfg.playerName = clientName;
    cfg.udpPort = 0;
    cfg.discoveryPort = 49777;
    cfg.relayUrl = kRelayUrl;
    cfg.accountId = accountId;

    std::atomic<bool> welcomeOk{false};
    std::atomic<bool> welcomeFailed{false};
    std::atomic<uint64_t> srvId{0};
    std::string failMsg;

    TransportCallbacks cb{};
    cb.onClientWelcome = [&](uint64_t /*lid*/, uint64_t sid, uint64_t /*hid*/,
                             const std::string& /*lname*/, const std::string& /*lv*/,
                             bool ok, const std::string& err) {
        if (ok) {
            srvId.store(sid);
            welcomeOk.store(true);
        } else {
            failMsg = err;
            welcomeFailed.store(true);
        }
    };

    RenetTransport client;
    client.init(cfg, cb);
    client.updateLocalIdentity(makeUserSteamId(accountId), clientName);

    if (!client.connectRoom(code, kRelayUrl, "")) {
        fprintf(stderr, "[CHILD] FAIL: connectRoom returned false\n");
        client.shutdown();
        return 10;
    }

    bool connected = waitFor(25000, [&]() { return welcomeOk.load() || welcomeFailed.load(); });
    if (!connected || !welcomeOk.load()) {
        fprintf(stderr, "[CHILD] FAIL: welcome timeout/fail (err='%s')\n", failMsg.c_str());
        client.shutdown();
        return 11;
    }
    uint64_t sid = srvId.load();
    if (expectedHostSrvId != 0 && sid != expectedHostSrvId) {
        fprintf(stderr, "[CHILD] FAIL: serverId mismatch got=%llu expect=%llu\n", sid, expectedHostSrvId);
        client.shutdown();
        return 12;
    }
    printf("[CHILD] WELCOME ok! serverId=%llu\n", sid);
    fflush(stdout);

    // Send ch0 unreliable + ch1 8KB fragmented reliable
    auto msg0 = makePattern(64, seedOut);
    auto msg1 = makePattern(8192, static_cast<uint8_t>(seedOut + 1));
    client.sendP2P(false, sid, msg0.data(), static_cast<uint32_t>(msg0.size()), 0, 0);
    client.sendP2P(false, sid, msg1.data(), static_cast<uint32_t>(msg1.size()), 2, 1);

    // Receive ch0 unreliable + ch1 8KB fragmented reliable from host
    std::vector<uint8_t> got0, got1;
    uint64_t from0 = 0, from1 = 0;
    if (!readExactPacket(client, false, 0, 15000, got0, from0) || got0 != makePattern(64, seedIn)) {
        fprintf(stderr, "[CHILD] FAIL: ch0 recv mismatch (size=%zu)\n", got0.size());
        client.shutdown();
        return 13;
    }
    if (!readExactPacket(client, false, 1, 15000, got1, from1) || got1 != makePattern(8192, static_cast<uint8_t>(seedIn + 1))) {
        fprintf(stderr, "[CHILD] FAIL: ch1 8KB recv mismatch (size=%zu)\n", got1.size());
        client.shutdown();
        return 14;
    }

    // Small grace so host ACKs our last frame cleanly before BYE
    Sleep(200);
    printf("[CHILD] PASS! ch0(64B) + ch1(8192B) verified bit-for-bit over PurrNet Room!\n");
    fflush(stdout);
    client.disconnectClient();
    Sleep(100);
    client.shutdown();
    return 0;
}

static PROCESS_INFORMATION spawnRoomChild(const std::string& args) {
    char selfPath[MAX_PATH]{};
    GetModuleFileNameA(nullptr, selfPath, MAX_PATH);
    std::string cmd = "\"" + std::string(selfPath) + "\" " + args;
    std::vector<char> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back('\0');

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        fprintf(stderr, "FAIL: CreateProcessA failed (%lu) cmd=%s\n", GetLastError(), cmd.c_str());
    }
    return pi;
}

static int waitChild(PROCESS_INFORMATION& pi, DWORD timeoutMs) {
    if (!pi.hProcess) return -1;
    DWORD wr = WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD exitCode = 999;
    if (wr == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &exitCode);
    } else {
        TerminateProcess(pi.hProcess, 998);
        fprintf(stderr, "FAIL: child timed out after %lu ms\n", timeoutMs);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(exitCode);
}

static bool test1_DirectUdpWithDrop() {
    printf("\n=== TEST 1: Direct Local UDP + 25%% Simulated Packet Drop ===\n");
    fflush(stdout);

    const uint16_t port = 17777;
    const uint64_t hostUser = makeUserSteamId(1001);
    const uint64_t hostSrv  = makeServerSteamId(1001);
    const uint64_t lobbyId  = makeLobbySteamId(1001);
    const uint64_t cliUser  = makeUserSteamId(1002);

    Config hcfg{};
    hcfg.mode = Mode::LocalOnly;
    hcfg.udpPort = port;
    hcfg.discoveryPort = 48777;
    hcfg.playerName = "HostT1";
    hcfg.accountId = 1001;

    Config ccfg{};
    ccfg.mode = Mode::LocalOnly;
    ccfg.udpPort = 0;
    ccfg.discoveryPort = 48779;
    ccfg.playerName = "CliT1";
    ccfg.accountId = 1002;

    std::atomic<bool> hostGotReq{false};
    std::atomic<bool> cliWelcome{false};
    std::atomic<uint64_t> peerId{0};
    std::atomic<uint64_t> cliSrvId{0};

    TransportCallbacks hcb{};
    hcb.onPeerRequest = [&](uint64_t rid) { peerId.store(rid); hostGotReq.store(true); };
    TransportCallbacks ccb{};
    ccb.onClientWelcome = [&](uint64_t, uint64_t sid, uint64_t, const std::string&, const std::string&, bool ok, const std::string&) {
        if (ok) { cliSrvId.store(sid); cliWelcome.store(true); }
    };

    RenetTransport host, client;
    host.init(hcfg, hcb);
    host.updateLocalIdentity(hostUser, "HostT1");
    host.updateServerMetadata(lobbyId, hostSrv, "RenetTest1", {{"gameversion", "1.0"}}, 4, true);
    host.startHost(Mode::LocalOnly, port, kRelayUrl, "", lobbyId, hostSrv, "RenetTest1");

    client.init(ccfg, ccb);
    client.updateLocalIdentity(cliUser, "CliT1");
    client.connectDirectIp("127.0.0.1:" + std::to_string(port), port);

    if (!waitFor(8000, [&]() { return hostGotReq.load() && cliWelcome.load(); })) {
        fprintf(stderr, "FAIL T1: handshake failed (hostReq=%d cliWelcome=%d)\n", hostGotReq.load(), cliWelcome.load());
        client.shutdown();
        host.shutdown();
        return false;
    }
    if (peerId.load() != cliUser || cliSrvId.load() != hostSrv) {
        fprintf(stderr, "FAIL T1: unexpected IDs peer=%llu srv=%llu\n", peerId.load(), cliSrvId.load());
        client.shutdown();
        host.shutdown();
        return false;
    }

    // Channel 0 unreliable without drop (guaranteed fast check on localhost)
    auto u0 = makePattern(120, 0x11);
    client.sendP2P(false, hostSrv, u0.data(), static_cast<uint32_t>(u0.size()), 0, 0);
    std::vector<uint8_t> got;
    uint64_t from = 0;
    if (!readExactPacket(host, true, 0, 5000, got, from) || got != u0 || from != cliUser) {
        fprintf(stderr, "FAIL T1: ch0 unreliable mismatch (size=%zu from=%llu)\n", got.size(), from);
        client.shutdown();
        host.shutdown();
        return false;
    }

    // Channel 1 8 KB fragmented reliable WITH 25% packet drop on BOTH ends!
    host.setSimulatedDropPercent(25);
    client.setSimulatedDropPercent(25);

    auto rC2H = makePattern(8192, 0x33);
    auto rH2C = makePattern(8192, 0x55);
    client.sendP2P(false, hostSrv, rC2H.data(), static_cast<uint32_t>(rC2H.size()), 2, 1);
    host.sendP2P(true, cliUser, rH2C.data(), static_cast<uint32_t>(rH2C.size()), 2, 1);

    if (!readExactPacket(host, true, 1, 15000, got, from) || got != rC2H) {
        fprintf(stderr, "FAIL T1: C->H 8KB under 25%% drop failed (size=%zu)\n", got.size());
        client.shutdown();
        host.shutdown();
        return false;
    }
    if (!readExactPacket(client, false, 1, 15000, got, from) || got != rH2C) {
        fprintf(stderr, "FAIL T1: H->C 8KB under 25%% drop failed (size=%zu)\n", got.size());
        client.shutdown();
        host.shutdown();
        return false;
    }

    host.setSimulatedDropPercent(0);
    client.setSimulatedDropPercent(0);

    // Wait briefly for ping/pong RTT
    Sleep(1200);
    auto cst = client.getStatus();
    printf("PASS T1: HELLO/WELCOME ok, ch0(120B) ok, bidirectional ch1(8192B) @25%% drop bit-for-bit ok, RTT=%dms\n", cst.pingMs);

    client.disconnectClient();
    bool sawBye = waitFor(3000, [&]() { return host.getStatus().peers.empty(); });
    printf("  Clean BYE observed on host: %s\n", sawBye ? "yes" : "no");

    client.shutdown();
    host.shutdown();
    return cst.pingMs >= 0;
}

static bool test2_LivePurrLayRelay() {
    printf("\n=== TEST 2: LIVE PurrNet PurrLay Relay (6-char Room Code) ===\n");
    fflush(stdout);

    const uint64_t hostUser = makeUserSteamId(2001);
    const uint64_t hostSrv  = makeServerSteamId(2001);
    const uint64_t lobbyId  = makeLobbySteamId(2001);
    const uint64_t cliUser  = makeUserSteamId(2002);

    Config hcfg{};
    hcfg.mode = Mode::PurrNetOnly;
    hcfg.udpPort = 0;
    hcfg.discoveryPort = 48781;
    hcfg.playerName = "HostT2";
    hcfg.relayUrl = kRelayUrl;
    hcfg.accountId = 2001;

    std::atomic<bool> gotPeer{false};
    std::atomic<uint64_t> peerId{0};
    TransportCallbacks hcb{};
    hcb.onPeerRequest = [&](uint64_t rid) { peerId.store(rid); gotPeer.store(true); };

    RenetTransport host;
    host.init(hcfg, hcb);
    host.updateLocalIdentity(hostUser, "HostT2");
    host.updateServerMetadata(lobbyId, hostSrv, "RenetPurrT2", {{"gameversion", "1.0"}}, 4, true);
    host.startHost(Mode::PurrNetOnly, 0, kRelayUrl, "", lobbyId, hostSrv, "RenetPurrT2");

    std::string roomCode;
    bool gotCode = waitFor(15000, [&]() {
        auto st = host.getStatus();
        if (st.roomCode.size() == 6) {
            roomCode = st.roomCode;
            return true;
        }
        return false;
    });
    if (!gotCode) {
        auto st = host.getStatus();
        fprintf(stderr, "FAIL T2: did not acquire 6-char PurrNet room code in 15s (status='%s' err='%s')\n",
                st.statusText.c_str(), st.error.c_str());
        host.shutdown();
        return false;
    }
    printf("  Host acquired LIVE room code: %s\n", roomCode.c_str());
    fflush(stdout);

    std::string args = "--room-client " + roomCode + " " + std::to_string(hostSrv) + " 2002 119 153";
    PROCESS_INFORMATION child = spawnRoomChild(args);
    if (!child.hProcess) {
        host.shutdown();
        return false;
    }

    if (!waitFor(25000, [&]() { return gotPeer.load(); }) || peerId.load() != cliUser) {
        fprintf(stderr, "FAIL T2: host did not receive peer over live PurrLay relay\n");
        waitChild(child, 2000);
        host.shutdown();
        return false;
    }

    std::vector<uint8_t> got0, got1;
    uint64_t from = 0;
    bool ok = true;
    if (!readExactPacket(host, true, 0, 15000, got0, from) || got0 != makePattern(64, 119)) {
        fprintf(stderr, "FAIL T2: host ch0 mismatch (size=%zu)\n", got0.size());
        ok = false;
    }
    if (ok && (!readExactPacket(host, true, 1, 15000, got1, from) || got1 != makePattern(8192, 120))) {
        fprintf(stderr, "FAIL T2: host ch1 8KB mismatch (size=%zu)\n", got1.size());
        ok = false;
    }

    auto out0 = makePattern(64, 153);
    auto out1 = makePattern(8192, 154);
    host.sendP2P(true, cliUser, out0.data(), static_cast<uint32_t>(out0.size()), 0, 0);
    host.sendP2P(true, cliUser, out1.data(), static_cast<uint32_t>(out1.size()), 2, 1);

    int crc = waitChild(child, 25000);
    host.shutdown();
    if (!ok || crc != 0) {
        fprintf(stderr, "FAIL T2: ok=%d childExit=%d\n", ok ? 1 : 0, crc);
        return false;
    }
    printf("PASS T2: Live PurrLay room '%s' verified bidirectionally (ch0 + 8KB ch1)!\n", roomCode.c_str());
    return true;
}

static bool test3_And_4_HybridAndDiscovery() {
    printf("\n=== TEST 3 & 4: Hybrid Simultaneous Multi-Client + LAN Auto-Discovery ===\n");
    fflush(stdout);

    const uint16_t port = 17778;
    const uint16_t discPort = 48785;
    const uint64_t hostUser = makeUserSteamId(3001);
    const uint64_t hostSrv  = makeServerSteamId(3001);
    const uint64_t lobbyId  = makeLobbySteamId(3001);
    const uint64_t roomCliId = makeUserSteamId(3002);
    const uint64_t udpCliId  = makeUserSteamId(3003);

    Config hcfg{};
    hcfg.mode = Mode::Hybrid;
    hcfg.udpPort = port;
    hcfg.discoveryPort = discPort;
    hcfg.playerName = "HostT3";
    hcfg.relayUrl = kRelayUrl;
    hcfg.accountId = 3001;

    std::atomic<int> reqCount{0};
    TransportCallbacks hcb{};
    hcb.onPeerRequest = [&](uint64_t) { reqCount.fetch_add(1); };

    RenetTransport host;
    host.init(hcfg, hcb);
    host.updateLocalIdentity(hostUser, "HostT3");
    host.updateServerMetadata(lobbyId, hostSrv, "RenetHybridLan", {{"gameversion", "1.0"}}, 4, true);
    host.startHost(Mode::Hybrid, port, kRelayUrl, "", lobbyId, hostSrv, "RenetHybridLan");

    std::string roomCode;
    bool gotCode = waitFor(15000, [&]() {
        auto st = host.getStatus();
        if (st.roomCode.size() == 6) { roomCode = st.roomCode; return true; }
        return false;
    });
    if (!gotCode) {
        fprintf(stderr, "FAIL T3: did not acquire room code in Hybrid mode\n");
        host.shutdown();
        return false;
    }
    printf("  Hybrid Host up: UDP :%u + LIVE Room '%s'\n", port, roomCode.c_str());
    fflush(stdout);

    // Client B (UDP) + Test 4 LAN Discovery client
    Config ccfg{};
    ccfg.mode = Mode::LocalOnly;
    ccfg.udpPort = 0;
    ccfg.discoveryPort = discPort;
    ccfg.playerName = "UdpCliT3";
    ccfg.accountId = 3003;

    std::atomic<bool> udpWelcome{false};
    TransportCallbacks ccb{};
    ccb.onClientWelcome = [&](uint64_t, uint64_t, uint64_t, const std::string&, const std::string&, bool ok, const std::string&) {
        if (ok) udpWelcome.store(true);
    };

    RenetTransport udpClient;
    udpClient.init(ccfg, ccb);
    udpClient.updateLocalIdentity(udpCliId, "UdpCliT3");

    // TEST 4: Discover host beacon on LAN before joining!
    LobbyEntry found{};
    bool discovered = waitFor(6000, [&]() {
        auto list = udpClient.getDiscoveredLobbies();
        for (const auto& e : list) {
            if (e.lobbySteamId == lobbyId && e.udpPort == port && e.serverName == "RenetHybridLan" && e.roomCode == roomCode) {
                found = e;
                return true;
            }
        }
        return false;
    });
    if (!discovered) {
        auto list = udpClient.getDiscoveredLobbies();
        fprintf(stderr, "FAIL T4: LAN beacon not discovered (count=%zu, expected lobby=%llu port=%u code='%s')\n",
                list.size(), lobbyId, port, roomCode.c_str());
        for (const auto& e : list) {
            fprintf(stderr, "  saw lobby=%llu port=%u name='%s' code='%s' ip=%s\n",
                    e.lobbySteamId, e.udpPort, e.serverName.c_str(), e.roomCode.c_str(), e.ip.c_str());
        }
        udpClient.shutdown();
        host.shutdown();
        return false;
    }
    printf("PASS T4: LAN discovery matched lobby=%llu ip=%s port=%u name='%s' roomCode='%s'\n",
           found.lobbySteamId, found.ip.c_str(), found.udpPort, found.serverName.c_str(), found.roomCode.c_str());

    // Now connect Client A (PurrNet Room subprocess) AND Client B (Direct UDP) simultaneously!
    std::string args = "--room-client " + roomCode + " " + std::to_string(hostSrv) + " 3002 65 81";
    PROCESS_INFORMATION child = spawnRoomChild(args);
    if (!child.hProcess) {
        udpClient.shutdown();
        host.shutdown();
        return false;
    }
    udpClient.connectDirectIp("127.0.0.1:" + std::to_string(port), port);

    bool bothConnected = waitFor(25000, [&]() {
        auto st = host.getStatus();
        bool hasRoom = false, hasUdp = false;
        for (const auto& p : st.peers) {
            if (p.steamId == roomCliId && p.viaRoom) hasRoom = true;
            if (p.steamId == udpCliId && !p.viaRoom) hasUdp = true;
        }
        return hasRoom && hasUdp && udpWelcome.load();
    });
    if (!bothConnected) {
        fprintf(stderr, "FAIL T3: both clients did not connect simultaneously (peers=%zu udpWelcome=%d)\n",
                host.getStatus().peers.size(), udpWelcome.load());
        waitChild(child, 2000);
        udpClient.shutdown();
        host.shutdown();
        return false;
    }
    printf("  Both Room client (%llu) and UDP client (%llu) connected simultaneously!\n", roomCliId, udpCliId);

    // Send from UDP client too
    auto uMsg0 = makePattern(64, 0x71);
    auto uMsg1 = makePattern(8192, 0x72);
    udpClient.sendP2P(false, hostSrv, uMsg0.data(), static_cast<uint32_t>(uMsg0.size()), 0, 0);
    udpClient.sendP2P(false, hostSrv, uMsg1.data(), static_cast<uint32_t>(uMsg1.size()), 2, 1);

    // Collect ch0 & ch1 from BOTH clients on Host
    std::map<uint64_t, std::vector<uint8_t>> got0, got1;
    bool allRecv = waitFor(15000, [&]() {
        for (int ch : {0, 1}) {
            uint32_t sz = 0;
            while (host.isP2PAvailable(true, &sz, ch)) {
                std::vector<uint8_t> buf(sz);
                uint32_t r = 0;
                uint64_t from = 0;
                if (host.readP2P(true, buf.data(), sz, &r, &from, ch)) {
                    buf.resize(r);
                    if (ch == 0) got0[from] = std::move(buf);
                    else got1[from] = std::move(buf);
                }
            }
        }
        return got0.count(roomCliId) && got1.count(roomCliId) && got0.count(udpCliId) && got1.count(udpCliId);
    });

    bool dataOk = allRecv
        && got0[roomCliId] == makePattern(64, 65)
        && got1[roomCliId] == makePattern(8192, 66)
        && got0[udpCliId]  == uMsg0
        && got1[udpCliId]  == uMsg1;

    // Reply to both clients
    auto h2r0 = makePattern(64, 81), h2r1 = makePattern(8192, 82);
    auto h2u0 = makePattern(64, 91), h2u1 = makePattern(8192, 92);
    host.sendP2P(true, roomCliId, h2r0.data(), static_cast<uint32_t>(h2r0.size()), 0, 0);
    host.sendP2P(true, roomCliId, h2r1.data(), static_cast<uint32_t>(h2r1.size()), 2, 1);
    host.sendP2P(true, udpCliId, h2u0.data(), static_cast<uint32_t>(h2u0.size()), 0, 0);
    host.sendP2P(true, udpCliId, h2u1.data(), static_cast<uint32_t>(h2u1.size()), 2, 1);

    std::vector<uint8_t> ug0, ug1;
    uint64_t from = 0;
    bool udpOk = readExactPacket(udpClient, false, 0, 10000, ug0, from) && ug0 == h2u0
              && readExactPacket(udpClient, false, 1, 10000, ug1, from) && ug1 == h2u1;

    int crc = waitChild(child, 25000);
    udpClient.shutdown();
    host.shutdown();

    if (!dataOk || !udpOk || crc != 0) {
        fprintf(stderr, "FAIL T3: dataOk=%d udpOk=%d childExit=%d\n", dataOk ? 1 : 0, udpOk ? 1 : 0, crc);
        return false;
    }
    printf("PASS T3: Hybrid Host served PurrNet Room + Direct UDP clients simultaneously!\n");
    return true;
}

int main(int argc, char** argv) {
    if (argc >= 7 && strcmp(argv[1], "--room-client") == 0) {
        return runRoomClientChild(
            argv[2],
            _strtoui64(argv[3], nullptr, 10),
            "RoomChild",
            static_cast<uint32_t>(strtoul(argv[4], nullptr, 10)),
            static_cast<uint8_t>(atoi(argv[5])),
            static_cast<uint8_t>(atoi(argv[6])));
    }

    logInit();
    bool t1 = test1_DirectUdpWithDrop();
    bool t2 = test2_LivePurrLayRelay();
    bool t34 = test3_And_4_HybridAndDiscovery();
    logShutdown();

    printf("\n=== SUMMARY ===\n");
    printf("  Test 1 (Direct UDP + 25%% drop): %s\n", t1 ? "PASS" : "FAIL");
    printf("  Test 2 (Live PurrLay Relay):    %s\n", t2 ? "PASS" : "FAIL");
    printf("  Test 3+4 (Hybrid + Discovery):  %s\n", t34 ? "PASS" : "FAIL");
    return (t1 && t2 && t34) ? 0 : 1;
}
