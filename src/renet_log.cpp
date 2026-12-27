#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "renet_log.h"

#include <windows.h>
#include <cstdarg>
#include <cstdio>

namespace renet {

static CRITICAL_SECTION g_logCs{};
static bool g_logReady = false;
static DWORD g_pid = 0;

void logInit() {
    if (g_logReady) return;
    InitializeCriticalSection(&g_logCs);
    g_pid = GetCurrentProcessId();
    CreateDirectoryW(L"Renet", nullptr);
    g_logReady = true;
}

void logShutdown() {
    if (!g_logReady) return;
    DeleteCriticalSection(&g_logCs);
    g_logReady = false;
}

void logMsg(const char* fmt, ...) {
    if (!g_logReady) logInit();
    SYSTEMTIME st{};
    GetLocalTime(&st);

    char msg[2048]{};
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char line[2200]{};
    int n = snprintf(line, sizeof(line), "[%02u:%02u:%02u.%03u][%lu] %s\r\n",
                     st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                     static_cast<unsigned long>(g_pid), msg);
    if (n <= 0) return;

    EnterCriticalSection(&g_logCs);
    char pidPath[64]{};
    snprintf(pidPath, sizeof(pidPath), "Renet\\renet_%lu.log", static_cast<unsigned long>(g_pid));

    auto writeFile = [&](const char* path) {
        HANDLE h = CreateFileA(path, FILE_APPEND_DATA,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(h, line, static_cast<DWORD>(n), &written, nullptr);
            CloseHandle(h);
        }
    };
    writeFile(pidPath);
    writeFile("Renet\\renet.log");
    LeaveCriticalSection(&g_logCs);
}

} // namespace renet
