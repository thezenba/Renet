#pragma once

#include "renet_transport.h"
#include <cstdint>
#include <string>

namespace renet {

// Installs IAT hooks for steam_api.dll inside vagante.exe.
// MUST be safe to call synchronously during DllMain(DLL_PROCESS_ATTACH)
// (no LoadLibrary, no sockets, no threads, no CRT file I/O).
bool installSteamIatHooks();

// Access the shared PurrNet-backed transport instance.
RenetTransport& getTransport();

// Identity / state helpers for UI and automation
uint64_t getLocalUserSteamId();
std::string getLocalPersonaName();
void setLocalPersonaName(const std::string& name);
bool isRenetActive();

// Initiates a client join into the given virtual lobby SteamID on the main thread
// (called from hookedClientDraw after RenetTransport receives PKT_WELCOME).
void triggerPendingUiJoin(void* clientPtr);

// Registers the callback fired on the main thread when a direct IP or PurrNet room
// connection completes its HELLO/WELCOME handshake.
void queueClientJoinOnMainThread(uint64_t lobbySteamId, uint64_t serverSteamId);
void queueHostOnMainThread();
void queueDisconnectOnMainThread();

// Consumed by the NetMenu::step hook (RVA 0x15f865) to trigger Vagante's own
// native Server creation path (NETMENU_HOST_STEAM = 3).
bool consumeForceHostReturnValue();

// Hook callback for main-thread work (called each frame from Client::draw hook)
void onMainThreadFrame(void* clientPtr);

// Clean shutdown
void shutdownRenet();

} // namespace renet
