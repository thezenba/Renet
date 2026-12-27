#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>
#include <GL/gl.h>

#include "renet_ui.h"
#include "renet_config.h"
#include "renet_log.h"
#include "renet_steam.h"
#include "renet_transport.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

using namespace Gdiplus;

namespace renet {

// ============================================================================
// Hook signatures & state
// ============================================================================
static constexpr uintptr_t RVA_CALL_CLIENT_DRAW = 0x2a24f5; // e8 26 0b ec ff -> 0x163020
static constexpr uintptr_t RVA_FN_CLIENT_DRAW   = 0x163020;
static constexpr uintptr_t RVA_CALL_NETMENU_STEP = 0x15f865; // e8 06 9b 15 00 -> 0x2b9370
static constexpr uintptr_t RVA_FN_NETMENU_STEP   = 0x2b9370;

using PFN_ClientDraw  = void (__thiscall*)(void* client, float alpha);
using PFN_NetMenuStep = int  (__thiscall*)(void* netMenu);
using PFN_SwapBuffers = BOOL (WINAPI*)(HDC hdc);

static PFN_ClientDraw  g_origClientDraw  = nullptr;
static PFN_NetMenuStep g_origNetMenuStep = nullptr;
static PFN_SwapBuffers g_origSwapBuffers = nullptr;
static HWND g_gameHwnd = nullptr;
static WNDPROC g_origWndProc = nullptr;
static bool g_hooksInstalled = false;

// UI state
static std::mutex g_uiMutex;
static bool g_open = false;
static int g_activeField = 0; // 0=none, 1=roomCode, 2=ipAddr, 3=nickname, 4=port, 5=relayUrl
static std::string g_inputRoomCode;
static std::string g_inputIp = "127.0.0.1:7777";
static std::string g_inputName;
static std::string g_inputPort = "7777";
static std::string g_inputRelay = "https://purrtransport.purrservers.com";
static std::string g_toast;
static ULONGLONG g_toastUntil = 0;

// GDI+ / OpenGL resources
static ULONG_PTR g_gdipToken = 0;
static GLuint g_panelTex = 0;
static GLuint g_hudTex = 0;
static int g_panelW = 540, g_panelH = 568;
static int g_hudW = 360, g_hudH = 38;
static RECT g_panelScreenRect{};
static int g_winW = 0, g_winH = 0;
static bool g_uiDirty = true;
static ULONGLONG g_lastPanelMs = 0;
static ULONGLONG g_lastHudMs = 0;

// Interactive hitboxes (in panel coordinates 0..g_panelW, 0..g_panelH)
struct HitZone {
    int id = 0;
    int x = 0, y = 0, w = 0, h = 0;
    std::string data;
};
static std::vector<HitZone> g_zones;

enum ZoneId : int {
    Z_CLOSE = 1,
    Z_COPY_CODE,
    Z_COPY_IP,
    Z_HOST,
    Z_DISCONNECT,
    Z_MODE_PREV,
    Z_MODE_NEXT,
    Z_FIELD_ROOM,
    Z_PASTE_ROOM,
    Z_JOIN_ROOM,
    Z_FIELD_IP,
    Z_PASTE_IP,
    Z_JOIN_IP,
    Z_FIELD_NAME,
    Z_SAVE_NAME,
    Z_FIELD_PORT,
    Z_FIELD_RELAY,
    Z_TOGGLE_HUD,
    Z_LAN_JOIN_BASE = 100,
};

static void setToast(const std::string& msg, DWORD ms = 3000) {
    std::lock_guard<std::mutex> lk(g_uiMutex);
    g_toast = msg;
    g_toastUntil = GetTickCount64() + ms;
    g_uiDirty = true;
}

static std::wstring toWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

static bool patchMem(void* addr, const void* data, size_t size) {
    DWORD oldProt = 0;
    if (!VirtualProtect(addr, size, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    memcpy(addr, data, size);
    FlushInstructionCache(GetCurrentProcess(), addr, size);
    VirtualProtect(addr, size, oldProt, &oldProt);
    return true;
}

static void** findIatSlot(HMODULE mod, const char* dllName, const char* fnName) {
    if (!mod) return nullptr;
    auto* base = reinterpret_cast<uint8_t*>(mod);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return nullptr;
    auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name; ++imp) {
        if (_stricmp(reinterpret_cast<const char*>(base + imp->Name), dllName) != 0) continue;
        auto* oft = reinterpret_cast<IMAGE_THUNK_DATA*>(
            base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* ft = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
        for (; oft->u1.AddressOfData; ++oft, ++ft) {
            if (IMAGE_SNAP_BY_ORDINAL(oft->u1.Ordinal)) continue;
            auto* byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + oft->u1.AddressOfData);
            if (strcmp(reinterpret_cast<const char*>(byName->Name), fnName) == 0) {
                return reinterpret_cast<void**>(&ft->u1.Function);
            }
        }
    }
    return nullptr;
}

// ============================================================================
// Actions
// ============================================================================
static std::string* activeFieldPtr() {
    switch (g_activeField) {
        case 1: return &g_inputRoomCode;
        case 2: return &g_inputIp;
        case 3: return &g_inputName;
        case 4: return &g_inputPort;
        case 5: return &g_inputRelay;
        default: return nullptr;
    }
}

static void applyPortAndRelayToConfig() {
    auto& cfg = getConfig();
    int p = atoi(g_inputPort.c_str());
    if (p > 0 && p <= 65535) cfg.udpPort = static_cast<uint16_t>(p);
    if (!g_inputRelay.empty()) cfg.relayUrl = g_inputRelay;
    saveConfig();
}

static void handleZoneClick(int id, const std::string& data) {
    auto st = getTransport().getStatus();
    auto& cfg = getConfig();

    if (id == Z_CLOSE) {
        g_open = false;
        g_activeField = 0;
        return;
    }
    if (id == Z_COPY_CODE) {
        if (!st.roomCode.empty()) {
            copyTextToClipboard(st.roomCode);
            setToast("Codigo copiado: " + st.roomCode);
        } else {
            setToast("Nenhuma sala PurrNet ativa.");
        }
        return;
    }
    if (id == Z_COPY_IP) {
        std::string ipTxt = st.localLanIp + ":" + std::to_string(st.udpPort ? st.udpPort : cfg.udpPort);
        copyTextToClipboard(ipTxt);
        setToast("IP copiado: " + ipTxt);
        return;
    }
    if (id == Z_HOST) {
        applyPortAndRelayToConfig();
        if (!g_inputName.empty()) setLocalPersonaName(g_inputName);
        queueHostOnMainThread();
        setToast("Iniciando host...");
        return;
    }
    if (id == Z_DISCONNECT) {
        queueDisconnectOnMainThread();
        setToast("Desconectando...");
        return;
    }
    if (id == Z_MODE_PREV || id == Z_MODE_NEXT) {
        int cur = static_cast<int>(cfg.mode);
        cur = (id == Z_MODE_NEXT) ? ((cur + 1) % 4) : ((cur + 3) % 4);
        cfg.mode = static_cast<Mode>(cur);
        saveConfig();
        setToast(std::string("Modo: ") + modeToDisplayPt(cfg.mode));
        return;
    }
    if (id == Z_FIELD_ROOM)  { g_activeField = 1; return; }
    if (id == Z_FIELD_IP)    { g_activeField = 2; return; }
    if (id == Z_FIELD_NAME)  { g_activeField = 3; return; }
    if (id == Z_FIELD_PORT)  { g_activeField = 4; return; }
    if (id == Z_FIELD_RELAY) { g_activeField = 5; return; }

    if (id == Z_PASTE_ROOM) {
        std::string t = readTextFromClipboard();
        t.erase(std::remove_if(t.begin(), t.end(), [](unsigned char c) { return !std::isalnum(c); }), t.end());
        for (auto& c : t) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (t.size() > 6) t.resize(6);
        g_inputRoomCode = t;
        g_activeField = 1;
        return;
    }
    if (id == Z_PASTE_IP) {
        std::string t = readTextFromClipboard();
        t.erase(std::remove_if(t.begin(), t.end(), [](unsigned char c) { return std::isspace(c); }), t.end());
        g_inputIp = t;
        g_activeField = 2;
        return;
    }
    if (id == Z_JOIN_ROOM) {
        applyPortAndRelayToConfig();
        if (!g_inputName.empty()) setLocalPersonaName(g_inputName);
        if (g_inputRoomCode.size() != 6) {
            setToast("Digite um codigo de 6 caracteres!");
            return;
        }
        getTransport().connectRoom(g_inputRoomCode, cfg.relayUrl, cfg.projectKey);
        setToast("Entrando na sala " + g_inputRoomCode + "...");
        return;
    }
    if (id == Z_JOIN_IP) {
        applyPortAndRelayToConfig();
        if (!g_inputName.empty()) setLocalPersonaName(g_inputName);
        if (g_inputIp.empty()) {
            setToast("Digite um endereco IP:porta!");
            return;
        }
        getTransport().connectDirectIp(g_inputIp, cfg.udpPort);
        setToast("Conectando em " + g_inputIp + "...");
        return;
    }
    if (id == Z_SAVE_NAME) {
        applyPortAndRelayToConfig();
        if (!g_inputName.empty()) {
            setLocalPersonaName(g_inputName);
            setToast("Configuracoes salvas!");
        }
        return;
    }
    if (id == Z_TOGGLE_HUD) {
        cfg.showHud = !cfg.showHud;
        saveConfig();
        return;
    }
    if (id >= Z_LAN_JOIN_BASE && !data.empty()) {
        if (!g_inputName.empty()) setLocalPersonaName(g_inputName);
        g_inputIp = data;
        getTransport().connectDirectIp(data, cfg.udpPort);
        setToast("Entrando na sala LAN " + data + "...");
        return;
    }
}

// ============================================================================
// GDI+ Rendering helpers
// ============================================================================
static void uploadBitmapToGl(Bitmap& bmp, GLuint& tex) {
    if (!tex) glGenTextures(1, &tex);
    Rect r(0, 0, bmp.GetWidth(), bmp.GetHeight());
    BitmapData bd{};
    if (bmp.LockBits(&r, ImageLockModeRead, PixelFormat32bppARGB, &bd) != Ok) return;

    // Convert BGRA (GDI+) to RGBA (OpenGL)
    std::vector<uint8_t> rgba(static_cast<size_t>(bmp.GetWidth()) * bmp.GetHeight() * 4);
    for (UINT y = 0; y < bmp.GetHeight(); ++y) {
        const auto* src = static_cast<const uint8_t*>(bd.Scan0) + y * bd.Stride;
        auto* dst = rgba.data() + y * bmp.GetWidth() * 4;
        for (UINT x = 0; x < bmp.GetWidth(); ++x) {
            dst[x * 4 + 0] = src[x * 4 + 2];
            dst[x * 4 + 1] = src[x * 4 + 1];
            dst[x * 4 + 2] = src[x * 4 + 0];
            dst[x * 4 + 3] = src[x * 4 + 3];
        }
    }
    bmp.UnlockBits(&bd);

    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, bmp.GetWidth(), bmp.GetHeight(), 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
}

static void drawQuad(GLuint tex, int x, int y, int w, int h) {
    glBindTexture(GL_TEXTURE_2D, tex);
    glBegin(GL_QUADS);
    glTexCoord2f(0.f, 0.f); glVertex2i(x, y);
    glTexCoord2f(1.f, 0.f); glVertex2i(x + w, y);
    glTexCoord2f(1.f, 1.f); glVertex2i(x + w, y + h);
    glTexCoord2f(0.f, 1.f); glVertex2i(x, y + h);
    glEnd();
}

static void fillRoundRect(Graphics& g, Brush& br, Pen* pen, int x, int y, int w, int h, int rad) {
    GraphicsPath path;
    int d = rad * 2;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
    g.FillPath(&br, &path);
    if (pen) g.DrawPath(pen, &path);
}

static void drawButton(Graphics& g, std::vector<HitZone>& zones, int id,
                       int x, int y, int w, int h, const std::wstring& label,
                       const Font& font, Color bg, Color border, Color fg, const std::string& data = {}) {
    SolidBrush br(bg);
    Pen pen(border, 1.0f);
    fillRoundRect(g, br, &pen, x, y, w, h, 5);
    SolidBrush textBr(fg);
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentCenter);
    fmt.SetLineAlignment(StringAlignmentCenter);
    RectF rc(static_cast<REAL>(x), static_cast<REAL>(y), static_cast<REAL>(w), static_cast<REAL>(h));
    g.DrawString(label.c_str(), -1, &font, rc, &fmt, &textBr);
    zones.push_back(HitZone{id, x, y, w, h, data});
}

static void drawTextBox(Graphics& g, std::vector<HitZone>& zones, int id, bool focused,
                        int x, int y, int w, int h, const std::string& text, const std::wstring& placeholder,
                        const Font& font) {
    SolidBrush br(Color(235, 16, 20, 28));
    Pen pen(focused ? Color(255, 80, 200, 255) : Color(180, 75, 92, 120), focused ? 1.5f : 1.0f);
    fillRoundRect(g, br, &pen, x, y, w, h, 4);
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentNear);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF rc(static_cast<REAL>(x + 8), static_cast<REAL>(y), static_cast<REAL>(w - 16), static_cast<REAL>(h));
    if (text.empty()) {
        SolidBrush phBr(Color(150, 140, 155, 175));
        g.DrawString(placeholder.c_str(), -1, &font, rc, &fmt, &phBr);
    } else {
        std::wstring ws = toWide(text);
        if (focused && ((GetTickCount64() / 450) % 2 == 0)) ws += L"|";
        SolidBrush txBr(Color(255, 235, 242, 252));
        g.DrawString(ws.c_str(), -1, &font, rc, &fmt, &txBr);
    }
    zones.push_back(HitZone{id, x, y, w, h, {}});
}

static void renderPanelTexture() {
    auto st = getTransport().getStatus();
    auto& cfg = getConfig();
    std::vector<HitZone> newZones;

    Bitmap bmp(g_panelW, g_panelH, PixelFormat32bppARGB);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.Clear(Color(0, 0, 0, 0));

    FontFamily ff(L"Segoe UI");
    Font fTitle(&ff, 14.5f, FontStyleBold, UnitPixel);
    Font fBig(&ff, 18.0f, FontStyleBold, UnitPixel);
    Font fSec(&ff, 11.5f, FontStyleBold, UnitPixel);
    Font fBody(&ff, 12.0f, FontStyleRegular, UnitPixel);
    Font fSmall(&ff, 10.5f, FontStyleRegular, UnitPixel);

    SolidBrush bg(Color(242, 18, 22, 31));
    Pen border(Color(220, 74, 152, 235), 1.5f);
    fillRoundRect(g, bg, &border, 1, 1, g_panelW - 2, g_panelH - 2, 10);

    // Header
    SolidBrush hdrBg(Color(255, 26, 36, 54));
    fillRoundRect(g, hdrBg, nullptr, 3, 3, g_panelW - 6, 40, 8);
    SolidBrush cWhite(Color(255, 240, 246, 255));
    SolidBrush cCyan(Color(255, 92, 210, 255));
    SolidBrush cMuted(Color(255, 158, 174, 198));
    SolidBrush cGreen(Color(255, 98, 228, 150));
    SolidBrush cAmber(Color(255, 255, 204, 102));

    g.DrawString(L"RENET  —  Multiplayer PurrNet", -1, &fTitle, PointF(14, 11), &cWhite);
    drawButton(g, newZones, Z_CLOSE, g_panelW - 64, 9, 52, 26, L"X [F9]", fSmall,
               Color(220, 62, 74, 98), Color(200, 110, 130, 165), Color(255, 235, 240, 250));

    int y = 52;

    // Status Card
    SolidBrush cardBg(Color(230, 24, 31, 44));
    Pen cardBorder(Color(160, 65, 86, 118), 1.0f);
    fillRoundRect(g, cardBg, &cardBorder, 14, y, g_panelW - 28, 92, 6);

    Brush* stBrush = (st.state == TransportState::Hosting || st.state == TransportState::ClientConnected)
                         ? static_cast<Brush*>(&cGreen)
                         : (st.state == TransportState::Failed ? static_cast<Brush*>(&cAmber) : static_cast<Brush*>(&cMuted));
    g.DrawString(toWide(st.statusText).c_str(), -1, &fSec, PointF(26, static_cast<REAL>(y + 8)), stBrush);

    // Room Code display
    std::wstring codeTxt = st.roomCode.empty() ? L"------" : toWide(st.roomCode);
    g.DrawString(L"Sala PurrNet:", -1, &fSmall, PointF(26, static_cast<REAL>(y + 30)), &cMuted);
    g.DrawString(codeTxt.c_str(), -1, &fBig, PointF(26, static_cast<REAL>(y + 44)), &cCyan);
    drawButton(g, newZones, Z_COPY_CODE, 140, y + 44, 72, 26, L"Copiar", fSmall,
               Color(240, 36, 86, 132), Color(255, 82, 178, 255), Color(255, 240, 248, 255));

    // LAN IP display
    std::string ipTxt = st.localLanIp + ":" + std::to_string(st.udpPort ? st.udpPort : cfg.udpPort);
    g.DrawString(L"IP Local (LAN):", -1, &fSmall, PointF(236, static_cast<REAL>(y + 30)), &cMuted);
    g.DrawString(toWide(ipTxt).c_str(), -1, &fBody, PointF(236, static_cast<REAL>(y + 49)), &cWhite);
    drawButton(g, newZones, Z_COPY_IP, g_panelW - 96, y + 44, 70, 26, L"Copiar IP", fSmall,
               Color(240, 44, 62, 88), Color(220, 96, 122, 160), Color(255, 235, 242, 252));

    // Peer summary line
    char peerLine[160]{};
    if (!st.peers.empty()) {
        std::string names;
        for (size_t i = 0; i < st.peers.size(); ++i) {
            if (i > 0) names += ", ";
            names += st.peers[i].name + " (" + std::to_string(st.peers[i].rttMs) + "ms"
                   + (st.peers[i].viaRoom ? " Sala" : (st.peers[i].isLoopback ? " Local" : " UDP")) + ")";
        }
        snprintf(peerLine, sizeof(peerLine), "Conectados: %s", names.c_str());
    } else {
        snprintf(peerLine, sizeof(peerLine), "Sem pares remotos conectados. Sem dependencia da Steam!");
    }
    g.DrawString(toWide(peerLine).c_str(), -1, &fSmall, PointF(26, static_cast<REAL>(y + 72)), &cMuted);

    y += 102;

    // Host buttons & Mode
    drawButton(g, newZones, Z_HOST, 14, y, 180, 30, L"Hospedar Partida", fSec,
               Color(245, 32, 124, 76), Color(255, 86, 218, 144), Color(255, 242, 255, 246));
    drawButton(g, newZones, Z_DISCONNECT, 202, y, 112, 30, L"Desconectar", fSec,
               Color(240, 118, 46, 46), Color(230, 210, 92, 92), Color(255, 255, 238, 238));
    drawButton(g, newZones, Z_TOGGLE_HUD, 322, y, g_panelW - 336, 30,
               cfg.showHud ? L"HUD Canto: ON" : L"HUD Canto: OFF", fSmall,
               Color(240, 42, 54, 74), Color(200, 90, 112, 146), Color(255, 232, 240, 252));

    y += 38;

    // Mode cycle row
    g.DrawString(L"Modo de Rede:", -1, &fSmall, PointF(16, static_cast<REAL>(y + 7)), &cMuted);
    drawButton(g, newZones, Z_MODE_PREV, 112, y, 28, 26, L"<", fSec,
               Color(240, 42, 56, 78), Color(200, 92, 124, 166), Color(255, 240, 248, 255));
    SolidBrush modeBg(Color(230, 28, 38, 56));
    fillRoundRect(g, modeBg, &cardBorder, 144, y, g_panelW - 190, 26, 4);
    StringFormat cfmt;
    cfmt.SetAlignment(StringAlignmentCenter);
    cfmt.SetLineAlignment(StringAlignmentCenter);
    g.DrawString(toWide(modeToDisplayPt(cfg.mode)).c_str(), -1, &fBody,
                 RectF(144, static_cast<REAL>(y), static_cast<REAL>(g_panelW - 190), 26), &cfmt, &cCyan);
    drawButton(g, newZones, Z_MODE_NEXT, g_panelW - 42, y, 28, 26, L">", fSec,
               Color(240, 42, 56, 78), Color(200, 92, 124, 166), Color(255, 240, 248, 255));

    y += 36;

    // Join by PurrNet Room Code
    g.DrawString(L"ENTRAR POR CODIGO DA SALA PURRNET (INTERNET SEM ABRIR PORTAS)", -1, &fSmall, PointF(16, static_cast<REAL>(y)), &cCyan);
    y += 16;
    drawTextBox(g, newZones, Z_FIELD_ROOM, g_activeField == 1, 14, y, 230, 28, g_inputRoomCode, L"Ex: K7QF2M", fBody);
    drawButton(g, newZones, Z_PASTE_ROOM, 252, y, 76, 28, L"Colar", fSmall,
               Color(240, 44, 60, 84), Color(200, 96, 122, 160), Color(255, 232, 240, 252));
    drawButton(g, newZones, Z_JOIN_ROOM, 336, y, g_panelW - 350, 28, L"Entrar na Sala", fSec,
               Color(245, 34, 96, 166), Color(255, 92, 188, 255), Color(255, 242, 248, 255));

    y += 38;

    // Join by Direct IP:Port
    g.DrawString(L"ENTRAR POR IP DIRETO / LOCALHOST (ZERO LATENCIA / ZERO SERVIDOR)", -1, &fSmall, PointF(16, static_cast<REAL>(y)), &cGreen);
    y += 16;
    drawTextBox(g, newZones, Z_FIELD_IP, g_activeField == 2, 14, y, 230, 28, g_inputIp, L"127.0.0.1:7777", fBody);
    drawButton(g, newZones, Z_PASTE_IP, 252, y, 76, 28, L"Colar", fSmall,
               Color(240, 44, 60, 84), Color(200, 96, 122, 160), Color(255, 232, 240, 252));
    drawButton(g, newZones, Z_JOIN_IP, 336, y, g_panelW - 350, 28, L"Conectar IP", fSec,
               Color(245, 32, 118, 86), Color(255, 92, 224, 158), Color(255, 242, 255, 246));

    y += 38;

    // Profile & settings
    g.DrawString(L"Apelido:", -1, &fSmall, PointF(16, static_cast<REAL>(y + 6)), &cMuted);
    drawTextBox(g, newZones, Z_FIELD_NAME, g_activeField == 3, 72, y, 210, 26, g_inputName, L"Seu nome", fBody);
    g.DrawString(L"Porta:", -1, &fSmall, PointF(292, static_cast<REAL>(y + 6)), &cMuted);
    drawTextBox(g, newZones, Z_FIELD_PORT, g_activeField == 4, 334, y, 76, 26, g_inputPort, L"7777", fBody);
    drawButton(g, newZones, Z_SAVE_NAME, 418, y, g_panelW - 432, 26, L"Salvar", fSec,
               Color(240, 52, 72, 102), Color(220, 108, 146, 198), Color(255, 238, 244, 255));

    y += 34;

    g.DrawString(L"Relay:", -1, &fSmall, PointF(16, static_cast<REAL>(y + 6)), &cMuted);
    drawTextBox(g, newZones, Z_FIELD_RELAY, g_activeField == 5, 72, y, g_panelW - 86, 26, g_inputRelay, L"https://purrtransport.purrservers.com", fSmall);

    y += 36;

    // Discovered LAN Lobbies
    g.DrawString(L"SALAS DESCOBERTAS NA REDE LOCAL (LAN)", -1, &fSmall, PointF(16, static_cast<REAL>(y)), &cAmber);
    y += 16;
    fillRoundRect(g, cardBg, &cardBorder, 14, y, g_panelW - 28, 104, 6);
    if (st.lanLobbies.empty()) {
        g.DrawString(L"Nenhuma sala LAN encontrada ainda. (Host precisa estar aberto na rede local)", -1, &fSmall,
                     RectF(24, static_cast<REAL>(y), static_cast<REAL>(g_panelW - 48), 104), &cfmt, &cMuted);
    } else {
        int ry = y + 8;
        int shown = 0;
        for (const auto& e : st.lanLobbies) {
            if (shown >= 3) break;
            std::string label = e.serverName + "  |  " + e.ip + ":" + std::to_string(e.udpPort)
                              + "  (" + std::to_string(e.playerCount) + "/" + std::to_string(e.maxPlayers) + ")";
            if (!e.roomCode.empty()) label += "  [" + e.roomCode + "]";
            g.DrawString(toWide(label).c_str(), -1, &fSmall, PointF(26, static_cast<REAL>(ry + 5)), &cWhite);
            std::string ipPort = e.ip + ":" + std::to_string(e.udpPort);
            drawButton(g, newZones, Z_LAN_JOIN_BASE + shown, g_panelW - 96, ry, 70, 24, L"Entrar", fSmall,
                       Color(245, 34, 118, 86), Color(255, 92, 224, 158), Color(255, 242, 255, 246), ipPort);
            ry += 30;
            shown++;
        }
    }

    y += 112;

    // Footer / Toast
    std::string footer;
    {
        std::lock_guard<std::mutex> lk(g_uiMutex);
        if (!g_toast.empty() && GetTickCount64() < g_toastUntil) footer = g_toast;
    }
    if (footer.empty()) {
        footer = "Motor: PurrNet Cheetah C17  |  Dica: F9 abre/fecha  |  Ctrl+V cola codigo";
    }
    g.DrawString(toWide(footer).c_str(), -1, &fSmall,
                 RectF(14, static_cast<REAL>(y), static_cast<REAL>(g_panelW - 28), 24), &cfmt,
                 footer.find("Motor:") == 0 ? static_cast<Brush*>(&cMuted) : static_cast<Brush*>(&cAmber));

    uploadBitmapToGl(bmp, g_panelTex);
    g_zones = std::move(newZones);
}

static void renderHudTexture() {
    auto st = getTransport().getStatus();

    Bitmap bmp(g_hudW, g_hudH, PixelFormat32bppARGB);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.Clear(Color(0, 0, 0, 0));

    FontFamily ff(L"Segoe UI");
    Font f(&ff, 11.5f, FontStyleBold, UnitPixel);

    SolidBrush bg(Color(215, 16, 22, 32));
    Pen border(Color(215, 72, 162, 238), 1.0f);
    fillRoundRect(g, bg, &border, 1, 1, g_hudW - 2, g_hudH - 2, 6);

    char line[160]{};
    if (st.state == TransportState::Hosting || st.state == TransportState::HostingStarting) {
        if (!st.roomCode.empty()) {
            snprintf(line, sizeof(line), "RENET  |  Sala: %s  |  :%u  |  %u/4  [F9]",
                     st.roomCode.c_str(), st.udpPort ? st.udpPort : getConfig().udpPort,
                     static_cast<unsigned>(st.peers.size() ? st.peers.size() : 1));
        } else {
            snprintf(line, sizeof(line), "RENET  |  LAN :%u  |  %u/4  [F9]",
                     st.udpPort ? st.udpPort : getConfig().udpPort,
                     static_cast<unsigned>(st.peers.size() ? st.peers.size() : 1));
        }
    } else if (st.state == TransportState::ClientConnected) {
        snprintf(line, sizeof(line), "RENET  |  %s  |  %dms  [F9]",
                 st.roomCode.empty() ? "UDP Local" : ("Sala: " + st.roomCode).c_str(), st.pingMs);
    } else if (st.state == TransportState::Idle) {
        snprintf(line, sizeof(line), "RENET  |  [F9] Multiplayer");
    } else {
        snprintf(line, sizeof(line), "RENET  |  %s  [F9]", st.statusText.c_str());
    }

    SolidBrush tx(Color(255, 220, 238, 255));
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentCenter);
    fmt.SetLineAlignment(StringAlignmentCenter);
    g.DrawString(toWide(line).c_str(), -1, &f,
                 RectF(8, 0, static_cast<REAL>(g_hudW - 16), static_cast<REAL>(g_hudH)), &fmt, &tx);

    uploadBitmapToGl(bmp, g_hudTex);
}

static bool isKeyDown(int vk) {
    return ((GetAsyncKeyState(vk) | GetKeyState(vk)) & 0x8000) != 0;
}

static void pollToggleHotkey(HWND hwnd) {
    static bool prevF9 = false;

    HWND fg = GetForegroundWindow();
    if (!fg || (fg != hwnd && !IsChild(fg, hwnd))) {
        prevF9 = false;
        return;
    }

    bool f9 = isKeyDown(VK_F9);
    bool mods = isKeyDown(VK_SHIFT) || isKeyDown(VK_CONTROL) || isKeyDown(VK_MENU);
    bool edge = f9 && !prevF9 && !mods;
    prevF9 = f9;

    if (edge) {
        g_open = !g_open;
        if (g_open) {
            g_inputName = getLocalPersonaName();
            g_inputPort = std::to_string(getConfig().udpPort);
            g_inputRelay = getConfig().relayUrl;
        } else {
            g_activeField = 0;
        }
        g_uiDirty = true;
        logMsg("Overlay F9 toggled: %s (win=%dx%d)", g_open ? "OPEN" : "CLOSED", g_winW, g_winH);
    }
}

static void drawOverlay(HDC hdc) {
    HWND hwnd = WindowFromDC(hdc);
    if (!hwnd) return;
    RECT rc{};
    if (!GetClientRect(hwnd, &rc)) return;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w < 200 || h < 160) return;
    if (w != g_winW || h != g_winH) {
        g_winW = w;
        g_winH = h;
        g_uiDirty = true;
    }

    pollToggleHotkey(hwnd);

    auto& cfg = getConfig();
    bool showBadge = cfg.showHud;
    if (!g_open && !showBadge) return;

    if (!g_gdipToken) {
        GdiplusStartupInput si;
        GdiplusStartup(&g_gdipToken, &si, nullptr);
    }

    // Vagante uses GLSL post-processing shaders + SFML texture matrices.
    // Save and temporarily reset modern GL state before fixed-function quads.
    using PFN_UseProgram      = void (APIENTRY*)(GLuint);
    using PFN_ActiveTexture   = void (APIENTRY*)(GLenum);
    using PFN_BindFramebuffer = void (APIENTRY*)(GLenum, GLuint);
    using PFN_BindBuffer      = void (APIENTRY*)(GLenum, GLuint);
    static PFN_UseProgram      pGlUseProgram      = nullptr;
    static PFN_ActiveTexture   pGlActiveTexture   = nullptr;
    static PFN_BindFramebuffer pGlBindFramebuffer = nullptr;
    static PFN_BindBuffer      pGlBindBuffer      = nullptr;
    static bool glProcsLoaded = false;
    if (!glProcsLoaded) {
        pGlUseProgram      = reinterpret_cast<PFN_UseProgram>(wglGetProcAddress("glUseProgram"));
        pGlActiveTexture   = reinterpret_cast<PFN_ActiveTexture>(wglGetProcAddress("glActiveTexture"));
        pGlBindFramebuffer = reinterpret_cast<PFN_BindFramebuffer>(wglGetProcAddress("glBindFramebuffer"));
        pGlBindBuffer      = reinterpret_cast<PFN_BindBuffer>(wglGetProcAddress("glBindBuffer"));
        glProcsLoaded = true;
    }

    GLint prevProg = 0, prevTexUnit = 0x84C0, prevFbo = 0, prevArrayBuf = 0, prevUnpackBuf = 0;
    if (pGlBindFramebuffer) glGetIntegerv(0x8CA6, &prevFbo);      // GL_FRAMEBUFFER_BINDING
    if (pGlUseProgram)      glGetIntegerv(0x8B8D, &prevProg);     // GL_CURRENT_PROGRAM
    if (pGlActiveTexture)   glGetIntegerv(0x84E0, &prevTexUnit);  // GL_ACTIVE_TEXTURE
    if (pGlBindBuffer) {
        glGetIntegerv(0x8894, &prevArrayBuf);                     // GL_ARRAY_BUFFER_BINDING
        glGetIntegerv(0x88EF, &prevUnpackBuf);                    // GL_PIXEL_UNPACK_BUFFER_BINDING
    }

    if (pGlBindFramebuffer) pGlBindFramebuffer(0x8D40, 0);        // GL_FRAMEBUFFER
    if (pGlUseProgram)      pGlUseProgram(0);
    if (pGlActiveTexture)   pGlActiveTexture(0x84C0);             // GL_TEXTURE0
    if (pGlBindBuffer) {
        pGlBindBuffer(0x8892, 0);                                 // GL_ARRAY_BUFFER
        pGlBindBuffer(0x88EC, 0);                                 // GL_PIXEL_UNPACK_BUFFER
    }

    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    GLint oldMode = GL_MODELVIEW;
    glGetIntegerv(GL_MATRIX_MODE, &oldMode);

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, w, h, 0, -1, 1);

    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    glMatrixMode(GL_TEXTURE);
    glPushMatrix();
    glLoadIdentity();

    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_STENCIL_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    ULONGLONG now = GetTickCount64();

    if (showBadge && !g_open) {
        if (g_uiDirty || !g_hudTex || !glIsTexture(g_hudTex) || (now - g_lastHudMs >= 300)) {
            renderHudTexture();
            g_lastHudMs = now;
            g_uiDirty = false;
        }
        if (g_hudTex) {
            glEnable(GL_TEXTURE_2D);
            glColor4f(1.f, 1.f, 1.f, 1.f);
            int hw = (g_hudW < w - 24) ? g_hudW : (w - 24);
            int hh = g_hudH * hw / g_hudW;
            drawQuad(g_hudTex, w - hw - 12, 12, hw, hh);
        }
    }

    if (g_open) {
        if (g_uiDirty || !g_panelTex || !glIsTexture(g_panelTex) || (now - g_lastPanelMs >= 250)) {
            renderPanelTexture();
            g_lastPanelMs = now;
            g_uiDirty = false;
        }

        // Subtle dim backdrop
        glDisable(GL_TEXTURE_2D);
        glColor4f(0.f, 0.f, 0.f, 0.42f);
        glBegin(GL_QUADS);
        glVertex2i(0, 0);
        glVertex2i(w, 0);
        glVertex2i(w, h);
        glVertex2i(0, h);
        glEnd();

        // Scale panel proportionally if the game window is smaller than 540x540
        int maxW = (w > 40) ? (w - 16) : w;
        int maxH = (h > 40) ? (h - 16) : h;
        float sx = static_cast<float>(maxW) / static_cast<float>(g_panelW);
        float sy = static_cast<float>(maxH) / static_cast<float>(g_panelH);
        float scale = std::min(1.0f, std::min(sx, sy));
        int drawW = static_cast<int>(g_panelW * scale);
        int drawH = static_cast<int>(g_panelH * scale);
        int px = (w - drawW) / 2;
        int py = (h - drawH) / 2;
        g_panelScreenRect = RECT{px, py, px + drawW, py + drawH};

        if (g_panelTex) {
            glEnable(GL_TEXTURE_2D);
            glColor4f(1.f, 1.f, 1.f, 1.f);
            drawQuad(g_panelTex, px, py, drawW, drawH);
        }
    }

    glMatrixMode(GL_TEXTURE);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(oldMode);
    glPopClientAttrib();
    glPopAttrib();

    if (pGlBindBuffer) {
        pGlBindBuffer(0x88EC, static_cast<GLuint>(prevUnpackBuf));
        pGlBindBuffer(0x8892, static_cast<GLuint>(prevArrayBuf));
    }
    if (pGlActiveTexture)   pGlActiveTexture(static_cast<GLenum>(prevTexUnit));
    if (pGlUseProgram)      pGlUseProgram(static_cast<GLuint>(prevProg));
    if (pGlBindFramebuffer) pGlBindFramebuffer(0x8D40, static_cast<GLuint>(prevFbo));
}

static void drawOverlayGuarded(HDC hdc) {
    if (!wglGetCurrentContext()) return;
    __try {
        drawOverlay(hdc);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logMsg("EXCEPTION inside Renet drawOverlay");
    }
}

// ============================================================================
// WndProc hook (mouse clicks, keyboard text input, Ctrl+V, swallow F9)
// ============================================================================
static LRESULT CALLBACK hookedWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if ((msg == WM_KEYDOWN || msg == WM_KEYUP) && wParam == VK_F9) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool alt  = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (!ctrl && !alt) return 0;
    }

    if (g_open) {
        if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
            g_open = false;
            g_activeField = 0;
            g_uiDirty = true;
            return 0;
        }
        if (msg == WM_LBUTTONDOWN) {
            int mx = static_cast<short>(LOWORD(lParam));
            int my = static_cast<short>(HIWORD(lParam));
            int rw = g_panelScreenRect.right - g_panelScreenRect.left;
            int rh = g_panelScreenRect.bottom - g_panelScreenRect.top;
            if (rw > 0 && rh > 0 &&
                mx >= g_panelScreenRect.left && my >= g_panelScreenRect.top &&
                mx < g_panelScreenRect.right && my < g_panelScreenRect.bottom) {
                int lx = (mx - g_panelScreenRect.left) * g_panelW / rw;
                int ly = (my - g_panelScreenRect.top) * g_panelH / rh;
                g_activeField = 0;
                for (const auto& z : g_zones) {
                    if (lx >= z.x && ly >= z.y && lx < z.x + z.w && ly < z.y + z.h) {
                        handleZoneClick(z.id, z.data);
                        break;
                    }
                }
                g_uiDirty = true;
                return 0;
            }
        }
        if (msg == WM_KEYDOWN) {
            if (wParam == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                auto* f = activeFieldPtr();
                if (f) {
                    std::string clip = readTextFromClipboard();
                    clip.erase(std::remove_if(clip.begin(), clip.end(), [](unsigned char c) { return c == '\r' || c == '\n'; }), clip.end());
                    if (g_activeField == 1) {
                        for (auto& c : clip) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                        if (clip.size() > 6) clip.resize(6);
                    }
                    *f = clip;
                    g_uiDirty = true;
                }
                return 0;
            }
            if (wParam == VK_RETURN) {
                if (g_activeField == 1) handleZoneClick(Z_JOIN_ROOM, {});
                else if (g_activeField == 2) handleZoneClick(Z_JOIN_IP, {});
                else if (g_activeField >= 3) handleZoneClick(Z_SAVE_NAME, {});
                g_uiDirty = true;
                return 0;
            }
            if (wParam == VK_BACK) {
                auto* f = activeFieldPtr();
                if (f && !f->empty()) {
                    f->pop_back();
                    g_uiDirty = true;
                }
                return 0;
            }
        }
        if (msg == WM_CHAR) {
            auto* f = activeFieldPtr();
            if (f && wParam >= 32 && wParam < 127) {
                char c = static_cast<char>(wParam);
                if (g_activeField == 1) {
                    if (std::isalnum(static_cast<unsigned char>(c)) && f->size() < 6) {
                        f->push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
                    }
                } else if (g_activeField == 4) {
                    if (std::isdigit(static_cast<unsigned char>(c)) && f->size() < 5) f->push_back(c);
                } else if (f->size() < 128) {
                    f->push_back(c);
                }
                g_uiDirty = true;
            }
            return 0;
        }
    }

    return CallWindowProcW(g_origWndProc, hwnd, msg, wParam, lParam);
}

// ============================================================================
// Hooks
// ============================================================================
static BOOL WINAPI hookedSwapBuffers(HDC hdc) {
    HWND hwnd = WindowFromDC(hdc);
    if (hwnd && hwnd != g_gameHwnd) {
        g_gameHwnd = hwnd;
        g_origWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&hookedWndProc)));
        logMsg("Subclassed game HWND %p for F9 overlay", hwnd);
    }
    drawOverlayGuarded(hdc);
    return g_origSwapBuffers ? g_origSwapBuffers(hdc) : FALSE;
}

static void __cdecl onDrawHook(void* client) {
    onMainThreadFrame(client);
}

// Vagante's LTCG Client::draw takes `this` in ECX and `float alpha` in XMM1
// (no stack arg). Preserve registers, flags, and XMM1 across our hook, then
// tail-jump so Client::draw returns directly to main().
static __declspec(naked) void hookedClientDraw() {
    __asm {
        pushfd
        pushad
        sub esp, 16
        movdqu xmmword ptr [esp], xmm1
        push ecx
        call onDrawHook
        add esp, 4
        movdqu xmm1, xmmword ptr [esp]
        add esp, 16
        popad
        popfd
        jmp g_origClientDraw
    }
}

static int __fastcall hookedNetMenuStep(void* netMenu, void* /*edx*/) {
    if (consumeForceHostReturnValue()) {
        logMsg("NetMenu::step hook returning NETMENU_HOST_STEAM(3)");
        return 3;
    }
    return g_origNetMenuStep ? g_origNetMenuStep(netMenu) : 0;
}

void installUiAndMainHooks() {
    if (g_hooksInstalled) return;
    g_hooksInstalled = true;

    uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    g_inputName = getLocalPersonaName();
    g_inputPort = std::to_string(getConfig().udpPort);
    g_inputRelay = getConfig().relayUrl;

    // 1. Hook Client::draw call site (RVA 0x2a24f5) — safe, untouched by NGPlusTrainer!
    {
        uintptr_t callSite = base + RVA_CALL_CLIENT_DRAW;
        uintptr_t fnAddr   = base + RVA_FN_CLIENT_DRAW;
        const uint8_t expect[5] = {0xe8, 0x26, 0x0b, 0xec, 0xff};
        if (memcmp(reinterpret_cast<const void*>(callSite), expect, 5) == 0) {
            g_origClientDraw = reinterpret_cast<PFN_ClientDraw>(fnAddr);
            int32_t newRel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hookedClientDraw) - (callSite + 5));
            patchMem(reinterpret_cast<void*>(callSite + 1), &newRel, sizeof(newRel));
            logMsg("Hooked Client::draw call site at RVA 0x%x", static_cast<unsigned>(RVA_CALL_CLIENT_DRAW));
        } else {
            logMsg("WARNING: Client::draw signature mismatch at RVA 0x%x", static_cast<unsigned>(RVA_CALL_CLIENT_DRAW));
        }
    }

    // 2. Hook NetMenu::step call site (RVA 0x15f865) — safe, untouched by NGPlusTrainer!
    {
        uintptr_t callSite = base + RVA_CALL_NETMENU_STEP;
        uintptr_t fnAddr   = base + RVA_FN_NETMENU_STEP;
        const uint8_t expect[5] = {0xe8, 0x06, 0x9b, 0x15, 0x00};
        if (memcmp(reinterpret_cast<const void*>(callSite), expect, 5) == 0) {
            g_origNetMenuStep = reinterpret_cast<PFN_NetMenuStep>(fnAddr);
            int32_t newRel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hookedNetMenuStep) - (callSite + 5));
            patchMem(reinterpret_cast<void*>(callSite + 1), &newRel, sizeof(newRel));
            logMsg("Hooked NetMenu::step call site at RVA 0x%x", static_cast<unsigned>(RVA_CALL_NETMENU_STEP));
        } else {
            logMsg("WARNING: NetMenu::step signature mismatch at RVA 0x%x", static_cast<unsigned>(RVA_CALL_NETMENU_STEP));
        }
    }

    // 3. Hook SwapBuffers IAT in VaganteContinue.dll (preferred, matches NGPlusTrainer chain) or vagante.exe
    HMODULE targetMod = GetModuleHandleW(L"VaganteContinue.dll");
    const char* label = "VaganteContinue.dll";
    if (!targetMod) {
        targetMod = GetModuleHandleW(nullptr);
        label = "vagante.exe";
    }
    void** slot = findIatSlot(targetMod, "gdi32.dll", "SwapBuffers");
    if (slot) {
        g_origSwapBuffers = reinterpret_cast<PFN_SwapBuffers>(*slot);
        void* hookPtr = reinterpret_cast<void*>(&hookedSwapBuffers);
        patchMem(slot, &hookPtr, sizeof(void*));
        logMsg("Hooked SwapBuffers IAT in %s (slot=%p orig=%p)", label, slot, g_origSwapBuffers);
    } else {
        logMsg("WARNING: SwapBuffers IAT slot not found in %s", label);
    }
}

bool isOverlayOpen() {
    return g_open;
}

} // namespace renet
