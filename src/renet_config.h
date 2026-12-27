#pragma once

#include <cstdint>
#include <string>

namespace renet {

enum class Mode : int {
    Hybrid = 0,     // Local/LAN UDP + PurrNet Room Code at the same time
    LocalOnly = 1,  // Local/LAN/Direct IP UDP only (zero internet)
    PurrNetOnly = 2,// PurrNet Room Code only (PurrLay or custom ws:// Cheetah relay)
    SteamOrig = 3,  // Bypass Renet and forward everything to real steam_api.dll
};

struct Config {
    Mode mode = Mode::Hybrid;
    std::string playerName;         // Empty -> read Steam persona name or Windows username
    bool playerNameCustom = false;
    uint16_t udpPort = 7777;
    uint16_t discoveryPort = 47777;
    std::string relayUrl = "https://purrtransport.purrservers.com";
    std::string projectKey;         // Optional PurrLay project key
    bool passThroughSteam = true;   // Keep real Steam stats/UGC/controller/remote storage if Steam is running
    bool showHud = true;            // Show compact top-right HUD badge when hosting/connected
    uint32_t accountId = 0;         // 0 -> auto-derived deterministically per slot
    int instanceSlot = 0;           // 0, 1, 2... for same-PC multi-instance support

    // CLI actions parsed from command line
    bool cliHost = false;
    std::string cliJoinCode;
    std::string cliJoinIp;
    bool cliForceRelay = false;
};

Config& getConfig();
void loadConfig();
void saveConfig();
void acquireInstanceSlot(Config& cfg);
void releaseInstanceSlot();
const char* modeToString(Mode m);
const char* modeToDisplayPt(Mode m);
Mode modeFromString(const std::string& s);

} // namespace renet
