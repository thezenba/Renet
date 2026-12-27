#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

#include "renet_steam.h"

// ============================================================================
// version.dll Proxy (forwards all 17 exports to SysWOW64\version.dll)
// ============================================================================
static HMODULE g_realVersion = nullptr;
static LONG g_iatHooked = 0;

static void ensureRealVersion() {
    if (g_realVersion) return;
    wchar_t sysDir[MAX_PATH]{};
    UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH - 16) return;
    wcscat_s(sysDir, L"\\version.dll");
    g_realVersion = LoadLibraryW(sysDir);
}

static FARPROC getProc(const char* name) {
    ensureRealVersion();
    return g_realVersion ? GetProcAddress(g_realVersion, name) : nullptr;
}

#define FWD_DEF(ret, name, params, args) \
    extern "C" ret WINAPI Proxy_##name params { \
        using Fn = ret (WINAPI*) params; \
        static Fn fn = nullptr; \
        if (!fn) fn = reinterpret_cast<Fn>(getProc(#name)); \
        return fn ? fn args : (ret)0; \
    }

FWD_DEF(BOOL,  GetFileVersionInfoA,        (LPCSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD_DEF(BOOL,  GetFileVersionInfoByHandle, (DWORD a, HANDLE b, LPVOID* c, PUINT d), (a, b, c, d))
FWD_DEF(BOOL,  GetFileVersionInfoExA,      (DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FWD_DEF(BOOL,  GetFileVersionInfoExW,      (DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FWD_DEF(DWORD, GetFileVersionInfoSizeA,    (LPCSTR a, LPDWORD b), (a, b))
FWD_DEF(DWORD, GetFileVersionInfoSizeExA,  (DWORD a, LPCSTR b, LPDWORD c), (a, b, c))
FWD_DEF(DWORD, GetFileVersionInfoSizeExW,  (DWORD a, LPCWSTR b, LPDWORD c), (a, b, c))
FWD_DEF(DWORD, GetFileVersionInfoSizeW,    (LPCWSTR a, LPDWORD b), (a, b))
FWD_DEF(BOOL,  GetFileVersionInfoW,        (LPCWSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD_DEF(DWORD, VerFindFileA,               (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DEF(DWORD, VerFindFileW,               (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DEF(DWORD, VerInstallFileA,            (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DEF(DWORD, VerInstallFileW,            (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD_DEF(DWORD, VerLanguageNameA,           (DWORD a, LPSTR b, DWORD c), (a, b, c))
FWD_DEF(DWORD, VerLanguageNameW,           (DWORD a, LPWSTR b, DWORD c), (a, b, c))
FWD_DEF(BOOL,  VerQueryValueA,             (LPCVOID a, LPCSTR b, LPVOID* c, PUINT d), (a, b, c, d))
FWD_DEF(BOOL,  VerQueryValueW,             (LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d), (a, b, c, d))

static bool isVaganteProcess() {
    wchar_t path[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0) return false;
    const wchar_t* base = wcsrchr(path, L'\\');
    base = base ? (base + 1) : path;
    return _wcsicmp(base, L"vagante.exe") == 0;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hMod);
        if (isVaganteProcess() && InterlockedCompareExchange(&g_iatHooked, 1, 0) == 0) {
            // ONLY patch vagante.exe's steam_api.dll IAT pointers here (zero loader-lock risk).
            // All Winsock / PurrNet / INI / UI hook initialization runs in SteamAPI_Init.
            renet::installSteamIatHooks();
        }
    }
    return TRUE;
}
