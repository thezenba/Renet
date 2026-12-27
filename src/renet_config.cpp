#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "renet_config.h"
#include "renet_log.h"

#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace renet {

static Config g_cfg{};
static HANDLE g_slotMutex = nullptr;
static const wchar_t* kIniPath = L".\\Renet\\renet.ini";

static std::string wideToUtf8(const wchar_t* w) {
    if (!w || !*w) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n - 1, nullptr, nullptr);
    return s;
}

static std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

static std::string readIniStr(const wchar_t* section, const wchar_t* key, const wchar_t* fallback) {
    wchar_t buf[512]{};
    GetPrivateProfileStringW(section, key, fallback, buf, 512, kIniPath);
    return wideToUtf8(buf);
}

static std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

const char* modeToString(Mode m) {
    switch (m) {
        case Mode::Hybrid:      return "hybrid";
        case Mode::LocalOnly:   return "local";
        case Mode::PurrNetOnly: return "purrnet";
        case Mode::SteamOrig:   return "steam";
    }
    return "hybrid";
}

const char* modeToDisplayPt(Mode m) {
    switch (m) {
        case Mode::Hybrid:      return "Hibrido (Local + PurrNet)";
        case Mode::LocalOnly:   return "Somente Local (LAN/UDP)";
        case Mode::PurrNetOnly: return "Somente PurrNet (Sala)";
        case Mode::SteamOrig:   return "Steam Original";
    }
    return "Hibrido (Local + PurrNet)";
}

Mode modeFromString(const std::string& s) {
    std::string lo = toLowerAscii(s);
    if (lo == "local" || lo == "lan" || lo == "udp") return Mode::LocalOnly;
    if (lo == "purrnet" || lo == "relay" || lo == "room" || lo == "cheetah") return Mode::PurrNetOnly;
    if (lo == "steam" || lo == "original") return Mode::SteamOrig;
    return Mode::Hybrid;
}

static uint32_t fnv1a(const char* s) {
    uint32_t h = 2166136261u;
    if (!s) return h;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
        h ^= *p;
        h *= 16777619u;
    }
    return h;
}

Config& getConfig() {
    return g_cfg;
}

void acquireInstanceSlot(Config& cfg) {
    if (g_slotMutex) return;
    uint32_t baseAcc = cfg.accountId;
    if (baseAcc == 0) {
        char comp[MAX_COMPUTERNAME_LENGTH + 1]{};
        DWORD compLen = MAX_COMPUTERNAME_LENGTH + 1;
        GetComputerNameA(comp, &compLen);
        char user[128]{};
        DWORD userLen = 128;
        GetUserNameA(user, &userLen);
        std::string seed = std::string(comp) + ":" + user;
        baseAcc = (fnv1a(seed.c_str()) & 0x0FFFFFFFu) | 0x00010000u;
    }

    for (int slot = 0; slot < 16; ++slot) {
        wchar_t mname[128]{};
        swprintf_s(mname, L"Local\\RenetSlot_%u_%d", baseAcc, slot);
        HANDLE h = CreateMutexW(nullptr, TRUE, mname);
        if (h) {
            DWORD err = GetLastError();
            if (err != ERROR_ALREADY_EXISTS) {
                g_slotMutex = h;
                cfg.instanceSlot = slot;
                if (cfg.accountId == 0) {
                    cfg.accountId = baseAcc + static_cast<uint32_t>(slot * 1009u);
                    if (cfg.accountId == 0) cfg.accountId = 1u + static_cast<uint32_t>(slot);
                }
                if (slot > 0 && !cfg.playerNameCustom && !cfg.playerName.empty()) {
                    char suf[16]{};
                    snprintf(suf, sizeof(suf), " (%d)", slot + 1);
                    cfg.playerName += suf;
                }
                logMsg("Acquired instance slot %d (accountId=%u)", slot, cfg.accountId);
                return;
            }
            CloseHandle(h);
        }
    }

    // Fallback using PID if all 16 slots appear held
    cfg.instanceSlot = static_cast<int>(GetCurrentProcessId() % 1000);
    if (cfg.accountId == 0) {
        cfg.accountId = ((baseAcc ^ GetCurrentProcessId()) & 0x0FFFFFFFu) | 0x00010000u;
    }
    logMsg("Fallback instance slot %d (accountId=%u)", cfg.instanceSlot, cfg.accountId);
}

void releaseInstanceSlot() {
    if (g_slotMutex) {
        ReleaseMutex(g_slotMutex);
        CloseHandle(g_slotMutex);
        g_slotMutex = nullptr;
    }
}

void loadConfig() {
    CreateDirectoryW(L"Renet", nullptr);
    g_cfg = Config{};

    // Read INI if present
    g_cfg.mode = modeFromString(readIniStr(L"renet", L"mode", L"hybrid"));
    std::string iniName = readIniStr(L"renet", L"player_name", L"");
    if (!iniName.empty()) {
        g_cfg.playerName = iniName;
        g_cfg.playerNameCustom = true;
    }
    int port = GetPrivateProfileIntW(L"renet", L"udp_port", 7777, kIniPath);
    if (port > 0 && port <= 65535) g_cfg.udpPort = static_cast<uint16_t>(port);

    int dport = GetPrivateProfileIntW(L"renet", L"discovery_port", 47777, kIniPath);
    if (dport > 0 && dport <= 65535) g_cfg.discoveryPort = static_cast<uint16_t>(dport);

    std::string relay = readIniStr(L"renet", L"relay_url", L"https://purrtransport.purrservers.com");
    if (!relay.empty()) g_cfg.relayUrl = relay;

    g_cfg.projectKey = readIniStr(L"renet", L"project_key", L"");
    g_cfg.passThroughSteam = GetPrivateProfileIntW(L"renet", L"pass_through_steam", 1, kIniPath) != 0;
    g_cfg.showHud = GetPrivateProfileIntW(L"renet", L"show_hud", 1, kIniPath) != 0;
    g_cfg.accountId = static_cast<uint32_t>(GetPrivateProfileIntW(L"renet", L"account_id", 0, kIniPath));

    // Parse CLI overrides
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::string arg = wideToUtf8(argv[i]);
            std::string lo = toLowerAscii(arg);
            if (lo == "--renet-host") {
                g_cfg.cliHost = true;
            } else if (lo == "--renet-join" && i + 1 < argc) {
                g_cfg.cliJoinCode = wideToUtf8(argv[++i]);
                for (auto& c : g_cfg.cliJoinCode) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            } else if (lo == "--renet-ip" && i + 1 < argc) {
                g_cfg.cliJoinIp = wideToUtf8(argv[++i]);
            } else if (lo == "--renet-name" && i + 1 < argc) {
                g_cfg.playerName = wideToUtf8(argv[++i]);
                g_cfg.playerNameCustom = true;
            } else if (lo == "--renet-port" && i + 1 < argc) {
                int p = std::atoi(wideToUtf8(argv[++i]).c_str());
                if (p > 0 && p <= 65535) g_cfg.udpPort = static_cast<uint16_t>(p);
            } else if (lo == "--renet-mode" && i + 1 < argc) {
                g_cfg.mode = modeFromString(wideToUtf8(argv[++i]));
            } else if (lo == "--renet-relay" && i + 1 < argc) {
                g_cfg.relayUrl = wideToUtf8(argv[++i]);
                g_cfg.cliForceRelay = true;
            } else if (lo == "--renet-id" && i + 1 < argc) {
                g_cfg.accountId = static_cast<uint32_t>(std::strtoul(wideToUtf8(argv[++i]).c_str(), nullptr, 10));
            }
        }
        LocalFree(argv);
    }

    if (g_cfg.playerName.empty()) {
        char user[128]{};
        DWORD len = 128;
        if (GetUserNameA(user, &len) && user[0]) {
            g_cfg.playerName = user;
        } else {
            g_cfg.playerName = "Vagante";
        }
    }

    acquireInstanceSlot(g_cfg);

    if (g_cfg.instanceSlot > 0 && g_cfg.playerNameCustom == false) {
        // Already appended slot suffix inside acquireInstanceSlot if non-empty
    } else if (g_cfg.instanceSlot > 0) {
        // Keep custom CLI/INI name intact when explicitly passed
    }
    logMsg("Config loaded: mode=%s port=%u dport=%u relay=%s name='%s' passSteam=%d cliHost=%d cliJoin='%s' cliIp='%s'",
           modeToString(g_cfg.mode),
           g_cfg.udpPort,
           g_cfg.discoveryPort,
           g_cfg.relayUrl.c_str(),
           g_cfg.playerName.c_str(),
           g_cfg.passThroughSteam ? 1 : 0,
           g_cfg.cliHost ? 1 : 0,
           g_cfg.cliJoinCode.c_str(),
           g_cfg.cliJoinIp.c_str());
}

void saveConfig() {
    CreateDirectoryW(L"Renet", nullptr);
    WritePrivateProfileStringW(L"renet", L"mode", utf8ToWide(modeToString(g_cfg.mode)).c_str(), kIniPath);
    if (g_cfg.playerNameCustom) {
        WritePrivateProfileStringW(L"renet", L"player_name", utf8ToWide(g_cfg.playerName).c_str(), kIniPath);
    }
    wchar_t num[32]{};
    swprintf_s(num, L"%u", static_cast<unsigned>(g_cfg.udpPort));
    WritePrivateProfileStringW(L"renet", L"udp_port", num, kIniPath);
    swprintf_s(num, L"%u", static_cast<unsigned>(g_cfg.discoveryPort));
    WritePrivateProfileStringW(L"renet", L"discovery_port", num, kIniPath);
    WritePrivateProfileStringW(L"renet", L"relay_url", utf8ToWide(g_cfg.relayUrl).c_str(), kIniPath);
    WritePrivateProfileStringW(L"renet", L"project_key", utf8ToWide(g_cfg.projectKey).c_str(), kIniPath);
    WritePrivateProfileStringW(L"renet", L"pass_through_steam", g_cfg.passThroughSteam ? L"1" : L"0", kIniPath);
    WritePrivateProfileStringW(L"renet", L"show_hud", g_cfg.showHud ? L"1" : L"0", kIniPath);
}

} // namespace renet
