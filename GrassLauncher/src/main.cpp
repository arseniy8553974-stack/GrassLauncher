#include <windows.h>
#include <windowsx.h>
#include <objbase.h>
#include <objidl.h>
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <shobjidl.h>
#include <uxtheme.h>

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "util.h"
#include "launcher.h"
#include "mods.h"
#include "progress.h"
#include "server.h"

#include "nlohmann/json.hpp"

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' " \
                        "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' " \
                        "language='*'\"")

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER (ECM_FIRST + 1)
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#define DWMWA_CAPTION_COLOR 35
#define DWMWA_TEXT_COLOR 36
#endif

#define WM_APP_MANIFEST (WM_APP + 1)
#define WM_APP_LOG (WM_APP + 2)
#define WM_APP_STATUS (WM_APP + 3)
#define WM_APP_PROGRESS (WM_APP + 4)
#define WM_APP_TASK_DONE (WM_APP + 5)
#define WM_APP_START (WM_APP + 6)
#define WM_APP_MODS_SEARCH_DONE (WM_APP + 20)
#define WM_APP_MODS_INSTALL_DONE (WM_APP + 21)
#define WM_APP_MODS_FABRIC_DONE (WM_APP + 22)
#define WM_APP_MODS_PROGRESS (WM_APP + 23)
#define WM_APP_MODS_STATUS (WM_APP + 24)
#define WM_APP_SERVER_PREPARED (WM_APP + 25)
#define WM_APP_SERVER_STOPPED (WM_APP + 26)
#define WM_APP_SERVER_IP (WM_APP + 27)
#define WM_APP_SERVER_UPNP (WM_APP + 28)

namespace {

const wchar_t* kMainClass = L"GrassLauncherMain";
const wchar_t* kButtonClass = L"GrassButton";
const wchar_t* kAppTitle = L"GrassLauncher — Minecraft";
const wchar_t* kVersionText = L"1.0";

enum ControlId {
    ID_VERSION_LIST = 100,
    ID_SEARCH,
    ID_SNAPSHOTS,
    ID_REFRESH,
    ID_PLAY,
    ID_USERNAME,
    ID_RAM,
    ID_JAVAPATH,
    ID_GAMEDIR,
    ID_BROWSE_JAVA,
    ID_BROWSE_DIR,
    ID_OPEN_FOLDER,
    ID_CLEAR_LOG,
    ID_LOG,
    ID_MODS,
    ID_SERVER,
    ID_MODS_SEARCH,
    ID_MODS_FIND,
    ID_MODS_LIST,
    ID_MODS_INSTALL,
    ID_MODS_FABRIC,
    ID_MODS_OPEN,
    ID_SRV_NAME,
    ID_SRV_PORT,
    ID_SRV_PLAYERS,
    ID_SRV_RAM,
    ID_SRV_MOTD,
    ID_SRV_START,
    ID_SRV_STOP,
    ID_SRV_OPEN,
    ID_SRV_COPY,
    ID_SRV_UPNP,
    ID_SRV_LOG
};

struct LauncherConfig {
    std::wstring username = L"Player";
    int ramMb = 4096;
    std::wstring gameDir;
    std::wstring javaPath;
    bool showSnapshots = false;
    std::wstring lastVersion;
    int windowW = 1160;
    int windowH = 780;
};

struct App {
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr;
    int dpi = 96;
    LauncherConfig cfg;

    std::vector<VersionEntry> versions;
    std::set<std::wstring> installed;
    std::wstring selectedId;
    std::wstring search;
    int visibleCount = 0;

    bool busy = false;
    bool manifestLoading = false;
    bool statusError = false;
    int progress = 0;
    std::wstring status = L"Запуск...";
    std::deque<std::wstring> logLines;

    HWND hSearch = nullptr;
    HWND hList = nullptr;
    HWND hSnapshots = nullptr;
    HWND hRefresh = nullptr;
    HWND hPlay = nullptr;
    HWND hUser = nullptr;
    HWND hRam = nullptr;
    HWND hJava = nullptr;
    HWND hGameDir = nullptr;
    HWND hBrowseJava = nullptr;
    HWND hBrowseDir = nullptr;
    HWND hOpenFolder = nullptr;
    HWND hClearLog = nullptr;
    HWND hLog = nullptr;
    HWND hMods = nullptr;
    HWND hServer = nullptr;
    std::vector<HWND> buttons;

    HWND focusedEdit = nullptr;
    RECT rcSearch{};
    RECT rcUser{};
    RECT rcRam{};
    RECT rcJava{};
    RECT rcGameDir{};
    RECT rcList{};
    RECT rcLogCard{};
    RECT rcLogEdit{};
    RECT rcVersionCard{};
    RECT rcSettingsCard{};
    RECT rcProgress{};
    RECT rcStatus{};
    RECT rcHeader{};
    RECT rcSidebar{};

    HFONT hFontBody = nullptr;
    HFONT hFontLog = nullptr;
    HBRUSH brInput = nullptr;
    HBRUSH brLog = nullptr;
    HBRUSH brList = nullptr;

    Gdiplus::Font* fTitle = nullptr;
    Gdiplus::Font* fSubtitle = nullptr;
    Gdiplus::Font* fH1 = nullptr;
    Gdiplus::Font* fH2 = nullptr;
    Gdiplus::Font* fVersion = nullptr;
    Gdiplus::Font* fBody = nullptr;
    Gdiplus::Font* fBodyBold = nullptr;
    Gdiplus::Font* fSmall = nullptr;
    Gdiplus::Font* fSmallBold = nullptr;
    Gdiplus::Font* fTiny = nullptr;
    Gdiplus::Font* fPlay = nullptr;
    Gdiplus::Font* fChip = nullptr;

    HICON iconBig = nullptr;
    HICON iconSmall = nullptr;
};

App g;
ULONG_PTR g_gdiplusToken = 0;

struct ModsState {
    HWND hwnd = nullptr;
    HWND hSearch = nullptr;
    HWND hFind = nullptr;
    HWND hList = nullptr;
    HWND hInstall = nullptr;
    HWND hFabric = nullptr;
    HWND hOpen = nullptr;
    std::wstring gameDir;
    std::wstring gameVersion;
    std::wstring username;
    std::vector<ModSearchHit> hits;
    int selected = -1;
    bool loading = false;
    bool installing = false;
    bool fabricInstalled = false;
    std::wstring fabricId;
    std::wstring status = L"Введите запрос и нажмите «Найти»";
    bool statusError = false;
    int progress = 0;
    RECT rcSearch{};
    RECT rcList{};
    RECT rcDetails{};
    RECT rcFabric{};
    RECT rcStatus{};
    RECT rcProgress{};
    RECT rcHeader{};
};

struct ServerUiState {
    HWND hwnd = nullptr;
    HWND hName = nullptr;
    HWND hPort = nullptr;
    HWND hPlayers = nullptr;
    HWND hRam = nullptr;
    HWND hMotd = nullptr;
    HWND hStart = nullptr;
    HWND hStop = nullptr;
    HWND hOpen = nullptr;
    HWND hCopy = nullptr;
    HWND hUpnp = nullptr;
    HWND hLog = nullptr;
    std::wstring gameDir;
    std::wstring versionId;
    std::wstring versionUrl;
    std::wstring username;
    std::wstring status = L"Сервер не запущен";
    bool statusError = false;
    std::wstring serverDir;
    std::wstring publicIp;
    std::wstring localIp;
    std::wstring upnpMessage;
    bool upnpOk = false;
    bool starting = false;
    bool stopping = false;
    bool upnpBusy = false;
    bool publicIpBusy = false;
    bool publicIpTried = false;
    ServerProcess proc;
    std::wstring logPath;
    uint64_t lastLogSize = 0;
    int progress = 0;
    RECT rcHeader{};
    RECT rcSettings{};
    RECT rcAddress{};
    RECT rcLogCard{};
    RECT rcLogEdit{};
    RECT rcStatus{};
    RECT rcProgress{};
};

ModsState g_mods;
ServerUiState g_srv;

struct ManifestResult {
    std::vector<VersionEntry> versions;
    std::wstring error;
};

struct ModsSearchResult {
    std::vector<ModSearchHit> hits;
    std::wstring error;
};

struct ModsInstallResult {
    bool ok = false;
    bool fabricOnly = false;
    std::wstring message;
    std::wstring fabricId;
};

struct ServerPrepareResult {
    bool ok = false;
    PreparedServer prepared;
    ServerConfig cfg;
    std::wstring error;
};

struct ServerUpnpResult {
    bool ok = false;
    std::wstring message;
};

int S(int value) {
    return MulDiv(value, g.dpi, 96);
}

int SystemDpiValue() {
    HDC dc = GetDC(nullptr);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return dpi > 0 ? dpi : 96;
}

namespace Col {
inline Gdiplus::Color Rgb(BYTE r, BYTE gg, BYTE b, BYTE a = 255) {
    return Gdiplus::Color(a, r, gg, b);
}
inline Gdiplus::Color BgTop() { return Rgb(26, 30, 36); }
inline Gdiplus::Color BgBottom() { return Rgb(15, 17, 21); }
inline Gdiplus::Color Sidebar() { return Rgb(26, 29, 34); }
inline Gdiplus::Color Card() { return Rgb(30, 34, 40); }
inline Gdiplus::Color CardHover() { return Rgb(38, 43, 51); }
inline Gdiplus::Color Input() { return Rgb(16, 18, 22); }
inline Gdiplus::Color LogBg() { return Rgb(14, 17, 21); }
inline Gdiplus::Color ListBg() { return Rgb(23, 26, 31); }
inline Gdiplus::Color Border() { return Rgb(44, 50, 59); }
inline Gdiplus::Color BorderLight() { return Rgb(52, 59, 70); }
inline Gdiplus::Color Text() { return Rgb(231, 235, 241); }
inline Gdiplus::Color Muted() { return Rgb(143, 152, 166); }
inline Gdiplus::Color Dim() { return Rgb(111, 120, 134); }
inline Gdiplus::Color Accent() { return Rgb(108, 198, 68); }
inline Gdiplus::Color AccentLight() { return Rgb(142, 224, 96); }
inline Gdiplus::Color AccentDark() { return Rgb(79, 154, 51); }
inline Gdiplus::Color AccentText() { return Rgb(11, 20, 8); }
inline Gdiplus::Color Danger() { return Rgb(229, 83, 75); }
inline Gdiplus::Color Snapshot() { return Rgb(217, 164, 65); }
inline Gdiplus::Color ReleaseBg() { return Rgb(31, 44, 27); }
inline Gdiplus::Color SnapshotBg() { return Rgb(51, 43, 26); }
inline Gdiplus::Color ChipBg() { return Rgb(35, 40, 48); }
inline Gdiplus::Color SelectedBg() { return Rgb(30, 42, 28); }
inline Gdiplus::Color Beta() { return Rgb(106, 174, 240); }
inline Gdiplus::Color BetaBg() { return Rgb(28, 40, 54); }
inline Gdiplus::Color Alpha() { return Rgb(196, 166, 126); }
inline Gdiplus::Color AlphaBg() { return Rgb(46, 39, 30); }
inline Gdiplus::Color Fabric() { return Rgb(190, 146, 255); }
inline Gdiplus::Color FabricBg() { return Rgb(43, 34, 55); }
}  // namespace Col

std::wstring GetEditText(HWND edit) {
    if (!edit) return {};
    int len = GetWindowTextLengthW(edit);
    std::wstring text((size_t)len + 1, L'\0');
    GetWindowTextW(edit, text.data(), len + 1);
    text.resize((size_t)len);
    return text;
}

void SetEditText(HWND edit, const std::wstring& text) {
    if (edit) SetWindowTextW(edit, text.c_str());
}

std::wstring ConfigPath() {
    return JoinPath(AppDataDir(), L".grasslauncher\\launcher.json");
}

bool IsValidUsername(const std::wstring& name) {
    if (name.size() < 3 || name.size() > 16) return false;
    for (wchar_t c : name) {
        bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                  (c >= L'0' && c <= L'9') || c == L'_';
        if (!ok) return false;
    }
    return true;
}

bool VersionIsSnapshot(const std::wstring& id) {
    for (const auto& v : g.versions)
        if (v.id == id) return v.type == L"snapshot";
    return false;
}

std::wstring TypeLabel(const std::wstring& type) {
    if (type == L"snapshot") return L"Снапшот";
    if (type == L"old_beta") return L"Бета";
    if (type == L"old_alpha") return L"Альфа";
    if (type == L"fabric") return L"Fabric";
    return L"Релиз";
}

std::wstring TypeChipText(const std::wstring& type) {
    if (type == L"snapshot") return L"СНАПШОТ";
    if (type == L"old_beta") return L"БЕТА";
    if (type == L"old_alpha") return L"АЛЬФА";
    if (type == L"fabric") return L"FABRIC";
    return L"РЕЛИЗ";
}

Gdiplus::Color TypeChipColor(const std::wstring& type) {
    if (type == L"snapshot") return Col::Snapshot();
    if (type == L"old_beta") return Col::Beta();
    if (type == L"old_alpha") return Col::Alpha();
    if (type == L"fabric") return Col::Fabric();
    return Col::Accent();
}

Gdiplus::Color TypeChipBg(const std::wstring& type) {
    if (type == L"snapshot") return Col::SnapshotBg();
    if (type == L"old_beta") return Col::BetaBg();
    if (type == L"old_alpha") return Col::AlphaBg();
    if (type == L"fabric") return Col::FabricBg();
    return Col::ReleaseBg();
}

// ---------------------------------------------------------------------------
// GDI+ drawing helpers
// ---------------------------------------------------------------------------

void AddRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius) {
    float d = radius * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.0f) {
        path.AddRectangle(r);
        return;
    }
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.GetRight() - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.GetBottom() - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRound(Gdiplus::Graphics& gfx, const Gdiplus::RectF& r, float radius,
               const Gdiplus::Color& fill, const Gdiplus::Color& border = Gdiplus::Color(0, 0, 0, 0),
               float borderWidth = 1.0f) {
    Gdiplus::GraphicsPath path;
    AddRoundRect(path, r, radius);
    Gdiplus::SolidBrush brush(fill);
    gfx.FillPath(&brush, &path);
    if (border.GetA() != 0) {
        Gdiplus::Pen pen(border, borderWidth);
        gfx.DrawPath(&pen, &path);
    }
}

float MeasureText(Gdiplus::Graphics& gfx, const std::wstring& text, Gdiplus::Font* font) {
    if (!font || text.empty()) return 0.0f;
    Gdiplus::RectF box;
    gfx.MeasureString(text.c_str(), (INT)text.size(), font, Gdiplus::PointF(0, 0), &box);
    return box.Width;
}

void DrawTextLine(Gdiplus::Graphics& gfx, const std::wstring& text, Gdiplus::Font* font,
                  const Gdiplus::Color& color, const Gdiplus::RectF& rect,
                  Gdiplus::StringAlignment align = Gdiplus::StringAlignmentNear,
                  bool ellipsis = true) {
    if (!font || text.empty() || rect.Width <= 0) return;
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(align);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    if (ellipsis) fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    Gdiplus::SolidBrush brush(color);
    gfx.DrawString(text.c_str(), (INT)text.size(), font, rect, &fmt, &brush);
}

void DrawInputFrame(Gdiplus::Graphics& gfx, const RECT& rect, bool focused) {
    if (rect.right <= rect.left) return;
    Gdiplus::Color border = focused ? Col::Accent() : Col::BorderLight();
    Gdiplus::Pen pen(border, focused ? 1.6f : 1.1f);
    gfx.DrawRectangle(&pen, (INT)rect.left, (INT)rect.top, (INT)(rect.right - rect.left - 1),
                      (INT)(rect.bottom - rect.top - 1));
}

// ---------------------------------------------------------------------------
// Fonts and brushes
// ---------------------------------------------------------------------------

Gdiplus::Font* MakeFont(float pt, int style, const wchar_t* family = L"Segoe UI") {
    float px = pt * (float)g.dpi / 72.0f;
    return new Gdiplus::Font(family, px, style, Gdiplus::UnitPixel);
}

void DeleteFonts() {
#define DELFONT(x) \
    delete x;      \
    x = nullptr;
    DELFONT(g.fTitle)
    DELFONT(g.fSubtitle)
    DELFONT(g.fH1)
    DELFONT(g.fH2)
    DELFONT(g.fVersion)
    DELFONT(g.fBody)
    DELFONT(g.fBodyBold)
    DELFONT(g.fSmall)
    DELFONT(g.fSmallBold)
    DELFONT(g.fTiny)
    DELFONT(g.fPlay)
    DELFONT(g.fChip)
#undef DELFONT
    if (g.hFontBody) {
        DeleteObject(g.hFontBody);
        g.hFontBody = nullptr;
    }
    if (g.hFontLog) {
        DeleteObject(g.hFontLog);
        g.hFontLog = nullptr;
    }
}

HFONT MakeHFont(int pt, bool bold, const wchar_t* family) {
    LOGFONTW lf{};
    lf.lfHeight = -MulDiv(pt, g.dpi, 72);
    lf.lfWeight = bold ? FW_SEMIBOLD : FW_NORMAL;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(lf.lfFaceName, family);
    return CreateFontIndirectW(&lf);
}

void CreateFonts() {
    g.fTitle = MakeFont(19.0f, Gdiplus::FontStyleBold);
    g.fSubtitle = MakeFont(9.0f, Gdiplus::FontStyleRegular);
    g.fH1 = MakeFont(18.0f, Gdiplus::FontStyleBold);
    g.fH2 = MakeFont(12.0f, Gdiplus::FontStyleBold);
    g.fVersion = MakeFont(11.0f, Gdiplus::FontStyleBold);
    g.fBody = MakeFont(9.5f, Gdiplus::FontStyleRegular);
    g.fBodyBold = MakeFont(9.5f, Gdiplus::FontStyleBold);
    g.fSmall = MakeFont(8.5f, Gdiplus::FontStyleRegular);
    g.fSmallBold = MakeFont(8.5f, Gdiplus::FontStyleBold);
    g.fTiny = MakeFont(7.5f, Gdiplus::FontStyleRegular);
    g.fPlay = MakeFont(15.0f, Gdiplus::FontStyleBold);
    g.fChip = MakeFont(9.5f, Gdiplus::FontStyleBold);
    g.hFontBody = MakeHFont(10, false, L"Segoe UI");
    g.hFontLog = MakeHFont(9, false, L"Consolas");
}

void CreateBrushes() {
    if (g.brInput) DeleteObject(g.brInput);
    if (g.brLog) DeleteObject(g.brLog);
    if (g.brList) DeleteObject(g.brList);
    g.brInput = CreateSolidBrush(RGB(16, 18, 22));
    g.brLog = CreateSolidBrush(RGB(14, 17, 21));
    g.brList = CreateSolidBrush(RGB(23, 26, 31));
}

// ---------------------------------------------------------------------------
// Custom button control
// ---------------------------------------------------------------------------

enum class BtnKind : int {
    Primary = 1,
    Secondary,
    Ghost,
    Browse,
    Toggle,
    Accent
};

struct BtnState {
    BtnKind kind = BtnKind::Secondary;
    std::wstring text;
    Gdiplus::Color backdrop = Gdiplus::Color(255, 30, 34, 40);
    bool hover = false;
    bool pressed = false;
    bool toggled = false;
    bool bulb = false;
};

void DrawBulb(Gdiplus::Graphics& gfx, const Gdiplus::RectF& r, const Gdiplus::Color& color);

void SetButtonText(HWND button, const std::wstring& text) {
    if (button) SetWindowTextW(button, text.c_str());
}

void SetButtonBulb(HWND button) {
    if (!button) return;
    auto* st = reinterpret_cast<BtnState*>(GetWindowLongPtrW(button, GWLP_USERDATA));
    if (!st) return;
    st->bulb = true;
    InvalidateRect(button, nullptr, FALSE);
}

void SetButtonToggle(HWND button, bool on) {
    if (button) SendMessageW(button, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
}

void SetButtonBackdrop(HWND button, Gdiplus::Color color) {
    if (!button) return;
    auto* st = reinterpret_cast<BtnState*>(GetWindowLongPtrW(button, GWLP_USERDATA));
    if (!st) return;
    st->backdrop = color;
    InvalidateRect(button, nullptr, FALSE);
}

void PaintButton(HWND hwnd, HDC hdc) {
    auto* st = reinterpret_cast<BtnState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;

    Gdiplus::Graphics gfx(hdc);
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gfx.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    {
        Gdiplus::SolidBrush backdrop(st->backdrop);
        gfx.FillRectangle(&backdrop, 0, 0, rc.right, rc.bottom);
    }

    bool enabled = IsWindowEnabled(hwnd) != FALSE;
    bool focused = GetFocus() == hwnd;
    float w = (float)rc.right;
    float h = (float)rc.bottom;
    float radius = (float)S(10);
    Gdiplus::RectF body(0.5f, 0.5f, w - 1.0f, h - 1.0f);

    if (st->kind == BtnKind::Primary || st->kind == BtnKind::Accent) {
        bool accent = st->kind == BtnKind::Accent;
        Gdiplus::Font* font = accent ? g.fBodyBold : g.fPlay;
        if (!enabled) {
            FillRound(gfx, body, radius, Col::Rgb(43, 49, 56), Col::Border());
            DrawTextLine(gfx, st->text, font, Col::Dim(),
                         Gdiplus::RectF(0, 0, w, h), Gdiplus::StringAlignmentCenter);
        } else {
            Gdiplus::Color top = st->pressed ? Col::AccentDark()
                                   : st->hover ? Col::Rgb(150, 232, 104)
                                               : Col::AccentLight();
            Gdiplus::Color bottom = st->pressed ? Col::Rgb(66, 130, 42)
                                      : st->hover ? Col::Rgb(101, 180, 62)
                                                  : Col::Rgb(85, 166, 48);
            Gdiplus::RectF shadow(0.5f, 2.0f, w - 1.0f, h - 2.0f);
            FillRound(gfx, shadow, radius, Gdiplus::Color(70, 0, 0, 0));
            Gdiplus::GraphicsPath path;
            AddRoundRect(path, body, radius);
            Gdiplus::LinearGradientBrush brush(Gdiplus::Point(0, 0), Gdiplus::Point(0, rc.bottom),
                                               top, bottom);
            gfx.FillPath(&brush, &path);
            Gdiplus::Pen border(Col::Rgb(126, 211, 88), 1.0f);
            gfx.DrawPath(&border, &path);

            if (accent) {
                DrawTextLine(gfx, st->text, font, Col::AccentText(),
                             Gdiplus::RectF(0, 0, w, h), Gdiplus::StringAlignmentCenter);
            } else {
                float tw = MeasureText(gfx, st->text, font);
                float textX = (w - tw) * 0.5f;
                Gdiplus::PointF tri[3] = {
                    Gdiplus::PointF(textX - (float)S(22), h * 0.5f - (float)S(7)),
                    Gdiplus::PointF(textX - (float)S(22), h * 0.5f + (float)S(7)),
                    Gdiplus::PointF(textX - (float)S(9), h * 0.5f)};
                Gdiplus::SolidBrush triBrush(Col::AccentText());
                gfx.FillPolygon(&triBrush, tri, 3);
                DrawTextLine(gfx, st->text, font, Col::AccentText(),
                             Gdiplus::RectF(textX, 0, tw + 2, h), Gdiplus::StringAlignmentNear,
                             false);
            }
        }
    } else if (st->kind == BtnKind::Toggle) {
        if (st->hover && enabled) {
            FillRound(gfx, body, radius, Col::Rgb(35, 40, 48));
        }
        float trackW = (float)S(38);
        float trackH = (float)S(20);
        float ty = (h - trackH) * 0.5f;
        Gdiplus::RectF track((float)S(2), ty, trackW, trackH);
        FillRound(gfx, track, trackH * 0.5f,
                  st->toggled ? Col::Accent() : Col::Rgb(58, 65, 76));
        float knob = trackH - (float)S(4);
        float kx = st->toggled ? track.X + trackW - knob - (float)S(2) : track.X + (float)S(2);
        Gdiplus::SolidBrush knobBrush(Col::Rgb(245, 248, 250));
        gfx.FillEllipse(&knobBrush, kx, ty + (float)S(2), knob, knob);
        DrawTextLine(gfx, st->text, g.fBody, enabled ? Col::Text() : Col::Dim(),
                     Gdiplus::RectF((float)S(48), 0, w - (float)S(50), h),
                     Gdiplus::StringAlignmentNear);
    } else {
        bool ghost = st->kind == BtnKind::Ghost;
        bool browse = st->kind == BtnKind::Browse;
        if (!ghost || st->hover) {
            Gdiplus::Color fill = st->hover && enabled ? Col::CardHover() : Col::Card();
            if (st->pressed && enabled) fill = Col::Rgb(45, 51, 60);
            if (!enabled) fill = Col::Rgb(32, 37, 43);
            FillRound(gfx, body, radius, fill, ghost ? Gdiplus::Color(0, 0, 0, 0) : Col::Border());
        }
        Gdiplus::Color textColor = enabled ? (ghost ? Col::Muted() : Col::Text()) : Col::Dim();
        Gdiplus::Font* font = browse ? g.fH2 : g.fBody;
        if (st->bulb) {
            float textW = MeasureText(gfx, st->text, font);
            float iconSize = h * 0.52f;
            float gap = (float)S(7);
            float contentW = iconSize + gap + textW;
            float startX = (w - contentW) * 0.5f;
            DrawBulb(gfx, Gdiplus::RectF(startX, (h - iconSize) * 0.5f, iconSize, iconSize),
                     textColor);
            DrawTextLine(gfx, st->text, font, textColor,
                         Gdiplus::RectF(startX + iconSize + gap, 0, textW + 2.0f, h),
                         Gdiplus::StringAlignmentNear, false);
        } else {
            DrawTextLine(gfx, st->text, font, textColor,
                         Gdiplus::RectF(0, 0, w, h), Gdiplus::StringAlignmentCenter);
        }
    }

    if (focused && enabled) {
        Gdiplus::GraphicsPath path;
        Gdiplus::RectF focusRect(2.0f, 2.0f, w - 4.0f, h - 4.0f);
        AddRoundRect(path, focusRect, radius * 0.8f);
        Gdiplus::Pen pen(Col::AccentLight(), 1.2f);
        gfx.DrawPath(&pen, &path);
    }
}

LRESULT CALLBACK ButtonProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<BtnState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = new BtnState();
            st->kind = (BtnKind)(INT_PTR)cs->lpCreateParams;
            st->text = cs->lpszName ? cs->lpszName : L"";
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            return TRUE;
        }
        case WM_NCDESTROY:
            delete st;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return 0;
        case WM_SETTEXT:
            if (st) {
                st->text = lParam ? (const wchar_t*)lParam : L"";
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return TRUE;
        case WM_GETTEXT:
            if (st && lParam && wParam > 0) {
                size_t n = std::min<size_t>((size_t)wParam - 1, st->text.size());
                memcpy((void*)lParam, st->text.c_str(), n * sizeof(wchar_t));
                ((wchar_t*)lParam)[n] = L'\0';
                return (LRESULT)n;
            }
            return 0;
        case WM_GETTEXTLENGTH:
            return st ? (LRESULT)st->text.size() : 0;
        case BM_SETCHECK:
            if (st) {
                st->toggled = wParam != 0;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case BM_GETCHECK:
            return st && st->toggled ? BST_CHECKED : BST_UNCHECKED;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintButton(hwnd, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (st && !st->hover) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                st->hover = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSELEAVE:
            if (st) {
                st->hover = false;
                st->pressed = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (IsWindowEnabled(hwnd)) {
                if (st) st->pressed = true;
                SetFocus(hwnd);
                SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (st) {
                bool wasPressed = st->pressed;
                st->pressed = false;
                ReleaseCapture();
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                RECT rc{};
                GetClientRect(hwnd, &rc);
                if (wasPressed && IsWindowEnabled(hwnd) && PtInRect(&rc, pt)) {
                    SendMessageW(GetParent(hwnd), WM_COMMAND,
                                 MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (st) {
                st->pressed = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_KEYDOWN:
            if ((wParam == VK_SPACE || wParam == VK_RETURN) && st && !st->pressed) {
                st->pressed = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_KEYUP:
            if ((wParam == VK_SPACE || wParam == VK_RETURN) && st && st->pressed) {
                st->pressed = false;
                if (IsWindowEnabled(hwnd)) {
                    SendMessageW(GetParent(hwnd), WM_COMMAND,
                                 MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        case WM_GETDLGCODE:
            return DLGC_BUTTON | DLGC_WANTARROWS;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

// ---------------------------------------------------------------------------
// Version list
// ---------------------------------------------------------------------------

const wchar_t* kListClass = L"GrassVersionList";

struct ListState {
    int scroll = 0;
    int hover = -1;
    bool tracking = false;
    bool dragging = false;
    int dragOffset = 0;
};

int ListItemHeight() {
    return S(56);
}

std::vector<int> FilteredIndices() {
    std::vector<int> out;
    std::wstring query = ToLower(Trim(g.search));
    out.reserve(g.versions.size());
    for (int i = 0; i < (int)g.versions.size(); ++i) {
        const VersionEntry& v = g.versions[(size_t)i];
        if (!g.cfg.showSnapshots && v.type == L"snapshot") continue;
        if (!query.empty() && !ContainsNoCase(v.id, query)) continue;
        out.push_back(i);
    }
    return out;
}

void UpdatePlayButton() {
    if (!g.hPlay) return;
    bool hasVersion = !g.selectedId.empty();
    EnableWindow(g.hPlay, (!g.busy && hasVersion) ? TRUE : FALSE);
    SetButtonText(g.hPlay, g.busy ? L"УСТАНОВКА..." : L"ИГРАТЬ");
}

void SelectFilteredVersion(int filteredPos) {
    auto list = FilteredIndices();
    if (filteredPos < 0 || filteredPos >= (int)list.size()) return;
    const VersionEntry& v = g.versions[(size_t)list[(size_t)filteredPos]];
    if (g.selectedId == v.id) return;
    g.selectedId = v.id;
    g.cfg.lastVersion = v.id;
    InvalidateRect(g.hList, nullptr, FALSE);
    InvalidateRect(g.hwnd, &g.rcHeader, FALSE);
    UpdatePlayButton();
}

void EnsureListSelectionVisible(int filteredPos) {
    if (!g.hList) return;
    RECT rc{};
    GetClientRect(g.hList, &rc);
    auto* st = reinterpret_cast<ListState*>(GetWindowLongPtrW(g.hList, GWLP_USERDATA));
    if (!st) return;
    int itemH = ListItemHeight();
    int top = filteredPos * itemH;
    int bottom = top + itemH;
    if (top < st->scroll) st->scroll = top;
    if (bottom > st->scroll + (int)rc.bottom) st->scroll = bottom - (int)rc.bottom;
    if (st->scroll < 0) st->scroll = 0;
    InvalidateRect(g.hList, nullptr, FALSE);
}

int SelectedFilteredPos() {
    auto list = FilteredIndices();
    for (int i = 0; i < (int)list.size(); ++i)
        if (g.versions[(size_t)list[(size_t)i]].id == g.selectedId) return i;
    return -1;
}

void PaintList(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

    Gdiplus::Graphics gfx(mem);
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gfx.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::SolidBrush bg(Col::ListBg());
    gfx.FillRectangle(&bg, 0, 0, rc.right, rc.bottom);

    auto* st = reinterpret_cast<ListState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    auto list = FilteredIndices();
    int itemH = ListItemHeight();
    int contentH = (int)list.size() * itemH;
    int maxScroll = std::max(0, contentH - (int)rc.bottom);
    if (st) {
        st->scroll = std::clamp(st->scroll, 0, maxScroll);
    }
    int scroll = st ? st->scroll : 0;

    int first = std::max(0, scroll / itemH);
    int last = std::min((int)list.size() - 1, (scroll + (int)rc.bottom) / itemH + 1);

    for (int pos = first; pos <= last; ++pos) {
        const VersionEntry& v = g.versions[(size_t)list[(size_t)pos]];
        float y = (float)(pos * itemH - scroll);
        Gdiplus::RectF item(4.0f, y + 2.0f, (float)rc.right - 8.0f, (float)itemH - 4.0f);
        bool selected = v.id == g.selectedId;
        bool hovered = st && st->hover == pos && !selected;

        if (selected || hovered) {
            FillRound(gfx, item, (float)S(8), selected ? Col::SelectedBg() : Col::CardHover());
        }
        if (selected) {
            Gdiplus::SolidBrush bar(Col::Accent());
            gfx.FillRectangle(&bar, 8.0f, y + (float)itemH * 0.5f - 10.0f, 3.0f, 20.0f);
        }

        bool installed = g.installed.count(v.id) > 0;
        float textX = 20.0f;
        float textW = (float)rc.right - textX - 18.0f;
        DrawTextLine(gfx, v.id, g.fBodyBold, Col::Text(),
                     Gdiplus::RectF(textX, y + 7.0f, textW, 22.0f));
        std::wstring meta = TypeLabel(v.type) + L" · " + FormatRuDate(ToUtf8(v.releaseTime));
        DrawTextLine(gfx, meta, g.fTiny, Col::Muted(),
                     Gdiplus::RectF(textX, y + 29.0f, textW, 18.0f));
        if (installed) {
            std::wstring badge = L"установлена";
            float bw = MeasureText(gfx, badge, g.fTiny);
            DrawTextLine(gfx, badge, g.fTiny, Col::Accent(),
                         Gdiplus::RectF((float)rc.right - bw - 14.0f, y + 29.0f, bw + 2.0f, 18.0f));
        }
    }

    if (list.empty()) {
        DrawTextLine(gfx, L"Версии не найдены", g.fSmall, Col::Dim(),
                     Gdiplus::RectF(0, 0, (float)rc.right, (float)rc.bottom),
                     Gdiplus::StringAlignmentCenter);
    }

    // Thin scrollbar.
    if (contentH > rc.bottom && st) {
        float trackX = (float)rc.right - 7.0f;
        float trackTop = 8.0f;
        float trackH = (float)rc.bottom - 16.0f;
        float thumbH = std::max((float)S(28), trackH * (float)rc.bottom / (float)contentH);
        float travel = trackH - thumbH;
        float thumbY = trackTop + (maxScroll > 0 ? (float)scroll / (float)maxScroll * travel : 0.0f);
        Gdiplus::SolidBrush track(Col::Rgb(32, 36, 42));
        gfx.FillRectangle(&track, trackX, trackTop, 4.0f, trackH);
        Gdiplus::SolidBrush thumb(Col::Rgb(78, 87, 99));
        gfx.FillRectangle(&thumb, trackX, thumbY, 4.0f, thumbH);
    }

    Gdiplus::Pen border(Col::Border(), 1.0f);
    gfx.DrawRectangle(&border, 0, 0, rc.right - 1, rc.bottom - 1);

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

void ListScrollBy(HWND hwnd, int delta) {
    auto* st = reinterpret_cast<ListState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int contentH = (int)FilteredIndices().size() * ListItemHeight();
    int maxScroll = std::max(0, contentH - (int)rc.bottom);
    int next = std::clamp(st->scroll + delta, 0, maxScroll);
    if (next != st->scroll) {
        st->scroll = next;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void ListClick(HWND hwnd, int x, int y, bool doubleClick) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    auto* st = reinterpret_cast<ListState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    auto list = FilteredIndices();
    int itemH = ListItemHeight();
    int contentH = (int)list.size() * itemH;
    int maxScroll = std::max(0, contentH - (int)rc.bottom);
    int scroll = st ? st->scroll : 0;

    if (contentH > rc.bottom && st && x >= rc.right - 12) {
        float trackTop = 8.0f;
        float trackH = (float)rc.bottom - 16.0f;
        float thumbH = std::max((float)S(28), trackH * (float)rc.bottom / (float)contentH);
        float travel = trackH - thumbH;
        float thumbY = trackTop + (maxScroll > 0 ? (float)scroll / (float)maxScroll * travel : 0.0f);
        if (y >= thumbY && y <= thumbY + thumbH) {
            st->dragging = true;
            st->dragOffset = y - (int)thumbY;
            SetCapture(hwnd);
        } else {
            ListScrollBy(hwnd, y < thumbY ? -(int)rc.bottom : (int)rc.bottom);
        }
        return;
    }

    int pos = (y + scroll) / itemH;
    if (pos < 0 || pos >= (int)list.size()) return;
    SelectFilteredVersion(pos);
    if (doubleClick && !g.busy) {
        PostMessageW(g.hwnd, WM_COMMAND, MAKEWPARAM(ID_PLAY, BN_CLICKED), 0);
    }
}

LRESULT CALLBACK ListProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ListState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE:
            st = new ListState();
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            return TRUE;
        case WM_NCDESTROY:
            delete st;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintList(hwnd);
            return 0;
        case WM_SIZE:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_MOUSEMOVE: {
            if (!st) return 0;
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            if (st->dragging) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                int contentH = (int)FilteredIndices().size() * ListItemHeight();
                int maxScroll = std::max(0, contentH - (int)rc.bottom);
                float trackH = (float)rc.bottom - 16.0f;
                float thumbH = std::max((float)S(28), trackH * (float)rc.bottom / (float)std::max(1, contentH));
                float travel = trackH - thumbH;
                if (travel > 0) {
                    float pos = (float)(y - st->dragOffset - 8) / travel;
                    pos = std::clamp(pos, 0.0f, 1.0f);
                    st->scroll = (int)(pos * (float)maxScroll);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (!st->tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                st->tracking = true;
            }
            int pos = -1;
            if (x >= 0 && x < 10000) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                int p = (y + st->scroll) / ListItemHeight();
                if (y >= 0 && y < rc.bottom && p >= 0 && p < (int)FilteredIndices().size()) pos = p;
            }
            if (pos != st->hover) {
                st->hover = pos;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (st) {
                st->tracking = false;
                st->hover = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            SetFocus(hwnd);
            ListClick(hwnd, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), false);
            return 0;
        case WM_LBUTTONDBLCLK:
            ListClick(hwnd, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), true);
            return 0;
        case WM_LBUTTONUP:
            if (st && st->dragging) {
                st->dragging = false;
                ReleaseCapture();
            }
            return 0;
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            ListScrollBy(hwnd, -delta / WHEEL_DELTA * ListItemHeight() * 2);
            return 0;
        }
        case WM_KEYDOWN: {
            int pos = SelectedFilteredPos();
            auto list = FilteredIndices();
            int last = (int)list.size() - 1;
            if (wParam == VK_DOWN && pos < last) {
                SelectFilteredVersion(pos + 1);
                EnsureListSelectionVisible(pos + 1);
            } else if (wParam == VK_UP && pos > 0) {
                SelectFilteredVersion(pos - 1);
                EnsureListSelectionVisible(pos - 1);
            } else if (wParam == VK_HOME && last >= 0) {
                SelectFilteredVersion(0);
                EnsureListSelectionVisible(0);
            } else if (wParam == VK_END && last >= 0) {
                SelectFilteredVersion(last);
                EnsureListSelectionVisible(last);
            } else if (wParam == VK_PRIOR || wParam == VK_NEXT) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                int page = std::max(1, (int)rc.bottom / ListItemHeight());
                int target = std::clamp(pos + (wParam == VK_NEXT ? page : -page), 0, last);
                SelectFilteredVersion(target);
                EnsureListSelectionVisible(target);
            } else if (wParam == VK_RETURN && !g.busy && !g.selectedId.empty()) {
                PostMessageW(g.hwnd, WM_COMMAND, MAKEWPARAM(ID_PLAY, BN_CLICKED), 0);
            }
            return 0;
        }
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------

void LoadConfig() {
    g.cfg.gameDir = DefaultGameDir();
    std::vector<uint8_t> data;
    if (!ReadFileBytes(ConfigPath(), data) || data.empty()) return;
    try {
        auto doc = nlohmann::json::parse(std::string(data.begin(), data.end()));
        if (doc.contains("username")) g.cfg.username = ToWide(doc.value("username", std::string("Player")));
        if (doc.contains("ramMb")) g.cfg.ramMb = doc.value("ramMb", 4096);
        if (doc.contains("gameDir")) g.cfg.gameDir = ToWide(doc.value("gameDir", std::string()));
        if (doc.contains("javaPath")) g.cfg.javaPath = ToWide(doc.value("javaPath", std::string()));
        if (doc.contains("showSnapshots")) g.cfg.showSnapshots = doc.value("showSnapshots", false);
        if (doc.contains("lastVersion")) g.cfg.lastVersion = ToWide(doc.value("lastVersion", std::string()));
        if (doc.contains("windowW")) g.cfg.windowW = doc.value("windowW", 1160);
        if (doc.contains("windowH")) g.cfg.windowH = doc.value("windowH", 780);
    } catch (...) {
    }
    g.cfg.ramMb = std::clamp(g.cfg.ramMb, 512, 65536);
    g.cfg.windowW = std::clamp(g.cfg.windowW, 960, 3840);
    g.cfg.windowH = std::clamp(g.cfg.windowH, 640, 2160);
    if (g.cfg.gameDir.empty()) g.cfg.gameDir = DefaultGameDir();
}

void SaveConfig() {
    if (g.hwnd) {
        RECT rc{};
        if (GetWindowRect(g.hwnd, &rc)) {
            g.cfg.windowW = MulDiv(rc.right - rc.left, 96, g.dpi);
            g.cfg.windowH = MulDiv(rc.bottom - rc.top, 96, g.dpi);
        }
    }
    g.cfg.windowW = std::clamp(g.cfg.windowW, 960, 3840);
    g.cfg.windowH = std::clamp(g.cfg.windowH, 640, 2160);
    nlohmann::json doc;
    doc["username"] = ToUtf8(g.cfg.username);
    doc["ramMb"] = g.cfg.ramMb;
    doc["gameDir"] = ToUtf8(g.cfg.gameDir);
    doc["javaPath"] = ToUtf8(g.cfg.javaPath);
    doc["showSnapshots"] = g.cfg.showSnapshots;
    doc["lastVersion"] = ToUtf8(g.cfg.lastVersion);
    doc["windowW"] = g.cfg.windowW;
    doc["windowH"] = g.cfg.windowH;
    std::string text = doc.dump(2);
    EnsureDir(PathDir(ConfigPath()));
    WriteFileBytes(ConfigPath(), text.data(), text.size());
}

// ---------------------------------------------------------------------------
// Progress bridge and log
// ---------------------------------------------------------------------------

struct UiProgress : IProgress {
    HWND target = nullptr;

    void Log(const std::wstring& line) override {
        if (target) PostMessageW(target, WM_APP_LOG, 0, (LPARAM)new std::wstring(line));
    }
    void Status(const std::wstring& text) override {
        if (target) PostMessageW(target, WM_APP_STATUS, 0, (LPARAM)new std::wstring(text));
    }
    void Percent(int percent) override {
        if (target) PostMessageW(target, WM_APP_PROGRESS, (WPARAM)percent, 0);
    }
};

void AppendLogLine(const std::wstring& line) {
    if (!g.hLog) return;
    g.logLines.push_back(line);
    while (g.logLines.size() > 500) g.logLines.pop_front();
    int len = GetWindowTextLengthW(g.hLog);
    SendMessageW(g.hLog, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    std::wstring text = line + L"\r\n";
    SendMessageW(g.hLog, EM_REPLACESEL, FALSE, (LPARAM)text.c_str());
    SendMessageW(g.hLog, EM_SCROLLCARET, 0, 0);
}

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------

void DrawEditHint(HWND hwnd, std::wstring* hint) {
    if (!hint || hint->empty()) return;
    if (GetWindowTextLengthW(hwnd) > 0) return;
    if (GetFocus() == hwnd) return;
    HDC hdc = GetDC(hwnd);
    if (!hdc) return;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    rc.left += S(10);
    rc.right -= S(6);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(111, 120, 134));
    HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    HFONT old = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    DrawTextW(hdc, hint->c_str(), -1, &rc,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (old) SelectObject(hdc, old);
    ReleaseDC(hwnd, hdc);
}

LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                  DWORD_PTR ref) {
    if (msg == WM_NCDESTROY) {
        delete reinterpret_cast<std::wstring*>(ref);
        RemoveWindowSubclass(hwnd, EditSubclassProc, id);
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
    switch (msg) {
        case WM_PAINT:
            DrawEditHint(hwnd, reinterpret_cast<std::wstring*>(ref));
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_CHAR:
        case WM_SETTEXT:
        case WM_PASTE:
        case WM_CUT:
        case WM_UNDO:
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        default:
            break;
    }
    return result;
}

HWND CreateEditControl(HWND parent, int id, DWORD extraStyle, const wchar_t* cue) {
    HWND h = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | extraStyle,
                             0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g.inst, nullptr);
    if (h) {
        SendMessageW(h, WM_SETFONT, (WPARAM)g.hFontBody, TRUE);
        SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
        if (cue) {
            auto* hint = new std::wstring(cue);
            SetWindowSubclass(h, EditSubclassProc, 1, (DWORD_PTR)hint);
        }
    }
    return h;
}

HWND CreateButton(HWND parent, int id, const wchar_t* text, BtnKind kind, int width, int height) {
    HWND h = CreateWindowExW(0, kButtonClass, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0,
                             S(width), S(height), parent, (HMENU)(INT_PTR)id, g.inst,
                             (LPVOID)(INT_PTR)kind);
    if (h) {
        SendMessageW(h, WM_SETFONT, (WPARAM)g.hFontBody, TRUE);
        g.buttons.push_back(h);
    }
    return h;
}

void CreateControls(HWND hwnd) {
    g.hSearch = CreateEditControl(hwnd, ID_SEARCH, 0, L"Поиск версии...");
    g.hList = CreateWindowExW(0, kListClass, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10,
                              hwnd, (HMENU)(INT_PTR)ID_VERSION_LIST, g.inst, nullptr);
    g.hSnapshots = CreateButton(hwnd, ID_SNAPSHOTS, L"Снапшоты", BtnKind::Toggle, 140, 28);
    g.hRefresh = CreateButton(hwnd, ID_REFRESH, L"Обновить", BtnKind::Ghost, 92, 28);
    g.hPlay = CreateButton(hwnd, ID_PLAY, L"ИГРАТЬ", BtnKind::Primary, 300, 60);

    g.hUser = CreateEditControl(hwnd, ID_USERNAME, 0, L"Никнейм");
    SendMessageW(g.hUser, EM_SETLIMITTEXT, 16, 0);
    g.hRam = CreateEditControl(hwnd, ID_RAM, ES_NUMBER, L"4096");
    SendMessageW(g.hRam, EM_SETLIMITTEXT, 5, 0);
    g.hJava = CreateEditControl(hwnd, ID_JAVAPATH, 0, L"Автоматически (Java скачается при необходимости)");
    g.hGameDir = CreateEditControl(hwnd, ID_GAMEDIR, 0, L"Папка игры");

    g.hBrowseJava = CreateButton(hwnd, ID_BROWSE_JAVA, L"Обзор...", BtnKind::Browse, 96, 36);
    g.hBrowseDir = CreateButton(hwnd, ID_BROWSE_DIR, L"Обзор...", BtnKind::Browse, 96, 36);
    g.hOpenFolder = CreateButton(hwnd, ID_OPEN_FOLDER, L"Папка", BtnKind::Secondary, 90, 30);
    g.hMods = CreateButton(hwnd, ID_MODS, L"Моды", BtnKind::Secondary, 88, 30);
    SetButtonBulb(g.hMods);
    g.hServer = CreateButton(hwnd, ID_SERVER, L"Сервер", BtnKind::Secondary, 96, 30);
    g.hClearLog = CreateButton(hwnd, ID_CLEAR_LOG, L"Очистить", BtnKind::Ghost, 78, 24);

    g.hLog = CreateWindowExW(0, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_READONLY |
                                 WS_VSCROLL | ES_AUTOVSCROLL,
                             0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_LOG, g.inst, nullptr);
    if (g.hLog) {
        SendMessageW(g.hLog, WM_SETFONT, (WPARAM)g.hFontLog, TRUE);
        SendMessageW(g.hLog, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(10), S(10)));
        SendMessageW(g.hLog, EM_SETLIMITTEXT, 0x7FFFFFFE, 0);
    }

    SetButtonBackdrop(g.hSnapshots, Col::Sidebar());
    SetButtonBackdrop(g.hRefresh, Col::Sidebar());
    SetButtonBackdrop(g.hPlay, Col::Rgb(20, 23, 28));
    SetButtonBackdrop(g.hClearLog, Col::Card());
    SetButtonBackdrop(g.hMods, Col::Card());
    SetButtonBackdrop(g.hServer, Col::Card());

    SetButtonToggle(g.hSnapshots, g.cfg.showSnapshots);
    SetEditText(g.hUser, g.cfg.username);
    SetEditText(g.hRam, std::to_wstring(g.cfg.ramMb));
    SetEditText(g.hJava, g.cfg.javaPath);
    SetEditText(g.hGameDir, g.cfg.gameDir);
    UpdatePlayButton();
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

void LayoutControls() {
    if (!g.hwnd) return;
    RECT rc{};
    GetClientRect(g.hwnd, &rc);
    int cw = rc.right;
    int ch = rc.bottom;
    int m = S(18);
    int sideW = S(330);

    g.rcSidebar = {m, m, m + sideW, ch - m};

    int sx = g.rcSidebar.left + S(20);
    int sw = sideW - S(40);
    int sy = g.rcSidebar.top;

    g.rcSearch = {sx, sy + S(92), sx + sw, sy + S(92) + S(36)};
    if (g.hSearch)
        MoveWindow(g.hSearch, g.rcSearch.left, g.rcSearch.top,
                   g.rcSearch.right - g.rcSearch.left, g.rcSearch.bottom - g.rcSearch.top, TRUE);
    if (g.hSnapshots) MoveWindow(g.hSnapshots, sx, sy + S(140), S(140), S(28), TRUE);
    if (g.hRefresh) MoveWindow(g.hRefresh, sx + sw - S(92), sy + S(140), S(92), S(28), TRUE);

    g.rcList = {sx, sy + S(180), sx + sw, g.rcSidebar.bottom - S(20)};
    if (g.hList)
        MoveWindow(g.hList, g.rcList.left, g.rcList.top, g.rcList.right - g.rcList.left,
                   g.rcList.bottom - g.rcList.top, TRUE);

    int rx = g.rcSidebar.right + m;
    int rw = cw - rx - m;
    g.rcHeader = {rx, m, rx + rw, m + S(96)};
    g.rcSettingsCard = {rx, g.rcHeader.bottom + S(12), rx + rw,
                        g.rcHeader.bottom + S(12) + S(272)};
    int playTop = g.rcSettingsCard.bottom + S(12);
    RECT rcPlay = {rx, playTop, rx + rw, playTop + S(60)};
    if (g.hPlay) MoveWindow(g.hPlay, rcPlay.left, rcPlay.top, rcPlay.right - rcPlay.left,
                            rcPlay.bottom - rcPlay.top, TRUE);

    g.rcProgress = {rx + S(2), rcPlay.bottom + S(12), rx + rw - S(2),
                    rcPlay.bottom + S(12) + S(8)};
    g.rcStatus = {rx, g.rcProgress.bottom + S(8), rx + rw, g.rcProgress.bottom + S(8) + S(22)};
    g.rcLogCard = {rx, g.rcStatus.bottom + S(10), rx + rw, ch - m};
    g.rcLogEdit = {g.rcLogCard.left + S(10), g.rcLogCard.top + S(34),
                   g.rcLogCard.right - S(10), g.rcLogCard.bottom - S(10)};

    if (g.hLog)
        MoveWindow(g.hLog, g.rcLogEdit.left, g.rcLogEdit.top,
                   std::max(10, (int)(g.rcLogEdit.right - g.rcLogEdit.left)),
                   std::max(10, (int)(g.rcLogEdit.bottom - g.rcLogEdit.top)), TRUE);
    if (g.hClearLog)
        MoveWindow(g.hClearLog, g.rcLogCard.right - S(10) - S(78), g.rcLogCard.top + S(5), S(78),
                   S(24), TRUE);
    int headerRight = g.rcHeader.right - S(20);
    int headerTop = g.rcHeader.top + S(12);
    int folderX = headerRight - S(90);
    int serverX = folderX - S(8) - S(96);
    int modsX = serverX - S(8) - S(88);
    if (g.hOpenFolder) MoveWindow(g.hOpenFolder, folderX, headerTop, S(90), S(30), TRUE);
    if (g.hServer) MoveWindow(g.hServer, serverX, headerTop, S(96), S(30), TRUE);
    if (g.hMods) MoveWindow(g.hMods, modsX, headerTop, S(88), S(30), TRUE);

    int px = rx + S(20);
    int innerW = rw - S(40);
    int row1 = g.rcSettingsCard.top + S(68);
    int nickW = std::min(S(300), innerW - S(170));
    g.rcUser = {px, row1, px + nickW, row1 + S(36)};
    g.rcRam = {px + nickW + S(20), row1, px + nickW + S(20) + S(110), row1 + S(36)};

    int row2 = g.rcSettingsCard.top + S(136);
    g.rcJava = {px, row2, px + innerW - S(108), row2 + S(36)};
    int row3 = g.rcSettingsCard.top + S(204);
    g.rcGameDir = {px, row3, px + innerW - S(108), row3 + S(36)};

    if (g.hUser)
        MoveWindow(g.hUser, g.rcUser.left, g.rcUser.top, g.rcUser.right - g.rcUser.left,
                   g.rcUser.bottom - g.rcUser.top, TRUE);
    if (g.hRam)
        MoveWindow(g.hRam, g.rcRam.left, g.rcRam.top, g.rcRam.right - g.rcRam.left,
                   g.rcRam.bottom - g.rcRam.top, TRUE);
    if (g.hJava)
        MoveWindow(g.hJava, g.rcJava.left, g.rcJava.top, g.rcJava.right - g.rcJava.left,
                   g.rcJava.bottom - g.rcJava.top, TRUE);
    if (g.hGameDir)
        MoveWindow(g.hGameDir, g.rcGameDir.left, g.rcGameDir.top,
                   g.rcGameDir.right - g.rcGameDir.left, g.rcGameDir.bottom - g.rcGameDir.top,
                   TRUE);
    if (g.hBrowseJava)
        MoveWindow(g.hBrowseJava, px + innerW - S(96), row2, S(96), S(36), TRUE);
    if (g.hBrowseDir)
        MoveWindow(g.hBrowseDir, px + innerW - S(96), row3, S(96), S(36), TRUE);

    if (g.hList) InvalidateRect(g.hList, nullptr, FALSE);
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

// ---------------------------------------------------------------------------
// Painting
// ---------------------------------------------------------------------------

void DrawCube(Gdiplus::Graphics& gfx, const Gdiplus::RectF& r) {
    float s = std::min(r.Width, r.Height);
    float cx = r.X + r.Width * 0.5f;
    float cy = r.Y + r.Height * 0.5f;
    Gdiplus::PointF top(cx, cy - s * 0.50f);
    Gdiplus::PointF right(cx + s * 0.50f, cy - s * 0.25f);
    Gdiplus::PointF mid(cx, cy);
    Gdiplus::PointF left(cx - s * 0.50f, cy - s * 0.25f);
    Gdiplus::PointF bottom(cx, cy + s * 0.50f);
    Gdiplus::PointF bottomLeft(cx - s * 0.50f, cy + s * 0.25f);
    Gdiplus::PointF bottomRight(cx + s * 0.50f, cy + s * 0.25f);

    Gdiplus::PointF topFace[4] = {top, right, mid, left};
    Gdiplus::PointF leftFace[4] = {left, mid, bottom, bottomLeft};
    Gdiplus::PointF rightFace[4] = {right, bottomRight, bottom, mid};

    Gdiplus::SolidBrush topBrush(Gdiplus::Color(255, 126, 205, 86));
    Gdiplus::SolidBrush leftBrush(Gdiplus::Color(255, 122, 84, 52));
    Gdiplus::SolidBrush rightBrush(Gdiplus::Color(255, 92, 62, 38));
    gfx.FillPolygon(&topBrush, topFace, 4);
    gfx.FillPolygon(&leftBrush, leftFace, 4);
    gfx.FillPolygon(&rightBrush, rightFace, 4);

    // Grass overhang.
    Gdiplus::PointF grassLeft[4] = {left, mid, Gdiplus::PointF(cx, cy + s * 0.14f),
                                    Gdiplus::PointF(cx - s * 0.50f, cy - s * 0.11f)};
    Gdiplus::PointF grassRight[4] = {right, Gdiplus::PointF(cx + s * 0.50f, cy - s * 0.11f),
                                     Gdiplus::PointF(cx, cy + s * 0.14f), mid};
    Gdiplus::SolidBrush grassBrush(Gdiplus::Color(255, 100, 172, 64));
    gfx.FillPolygon(&grassBrush, grassLeft, 4);
    gfx.FillPolygon(&grassBrush, grassRight, 4);
}

void DrawLogo(Gdiplus::Graphics& gfx, const Gdiplus::RectF& r) {
    Gdiplus::GraphicsPath path;
    AddRoundRect(path, r, r.Width * 0.24f);
    Gdiplus::LinearGradientBrush brush(Gdiplus::PointF(r.X, r.Y),
                                       Gdiplus::PointF(r.X, r.GetBottom()),
                                       Gdiplus::Color(255, 150, 224, 104),
                                       Gdiplus::Color(255, 76, 148, 46));
    gfx.FillPath(&brush, &path);
    Gdiplus::RectF cube(r.X + r.Width * 0.20f, r.Y + r.Height * 0.20f, r.Width * 0.60f,
                        r.Height * 0.60f);
    DrawCube(gfx, cube);
}

HICON CreateAppIcon(int size) {
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = size;
    bi.bV5Height = -size;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    HDC screen = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(screen, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!color) return nullptr;

    HDC mem = CreateCompatibleDC(nullptr);
    HBITMAP old = (HBITMAP)SelectObject(mem, color);
    {
        Gdiplus::Graphics gfx(mem);
        gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gfx.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        Gdiplus::GraphicsPath path;
        Gdiplus::RectF body(0.5f, 0.5f, (float)size - 1.0f, (float)size - 1.0f);
        AddRoundRect(path, body, (float)size * 0.22f);
        Gdiplus::LinearGradientBrush brush(Gdiplus::PointF(0, 0), Gdiplus::PointF(0, (float)size),
                                           Gdiplus::Color(255, 150, 224, 104),
                                           Gdiplus::Color(255, 76, 148, 46));
        gfx.FillPath(&brush, &path);
        DrawCube(gfx, Gdiplus::RectF((float)size * 0.17f, (float)size * 0.17f,
                                     (float)size * 0.66f, (float)size * 0.66f));
    }
    SelectObject(mem, old);
    DeleteDC(mem);

    std::vector<BYTE> mask((size_t)((size * size + 7) / 8), 0);
    HBITMAP maskBmp = CreateBitmap(size, size, 1, 1, mask.data());
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = maskBmp;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    if (maskBmp) DeleteObject(maskBmp);
    return icon;
}

void PaintSidebar(Gdiplus::Graphics& gfx) {
    FillRound(gfx, Gdiplus::RectF((float)g.rcSidebar.left, (float)g.rcSidebar.top,
                                  (float)(g.rcSidebar.right - g.rcSidebar.left),
                                  (float)(g.rcSidebar.bottom - g.rcSidebar.top)),
              (float)S(14), Col::Sidebar(), Col::Border());

    float x = (float)g.rcSidebar.left + (float)S(20);
    float y = (float)g.rcSidebar.top + (float)S(18);
    DrawLogo(gfx, Gdiplus::RectF(x, y, (float)S(38), (float)S(38)));
    float brandW = (float)(g.rcSidebar.right - g.rcSidebar.left) - (float)S(66);
    DrawTextLine(gfx, L"GrassLauncher", g.fTitle, Col::Text(),
                 Gdiplus::RectF(x + (float)S(50), y - 2.0f, brandW, 30.0f));
    DrawTextLine(gfx, L"Minecraft Launcher", g.fSmall, Col::Muted(),
                 Gdiplus::RectF(x + (float)S(50), y + (float)S(27), brandW, 18.0f));

    DrawInputFrame(gfx,
                   RECT{g.rcSearch.left - 1, g.rcSearch.top - 1, g.rcSearch.right + 1,
                        g.rcSearch.bottom + 1},
                   g.focusedEdit == g.hSearch);

    DrawTextLine(gfx, L"ВЕРСИИ", g.fTiny, Col::Dim(),
                 Gdiplus::RectF(x, (float)g.rcList.top - (float)S(23), 200.0f, 16.0f));

    if (!g.manifestLoading && g.versions.empty() && !g.statusError) {
        DrawTextLine(gfx, L"Список версий пуст", g.fSmall, Col::Dim(),
                     Gdiplus::RectF(x, (float)g.rcList.top + 20.0f, 240.0f, 20.0f));
    }
}

void PaintHeader(Gdiplus::Graphics& gfx) {
    FillRound(gfx, Gdiplus::RectF((float)g.rcHeader.left, (float)g.rcHeader.top,
                                  (float)(g.rcHeader.right - g.rcHeader.left),
                                  (float)(g.rcHeader.bottom - g.rcHeader.top)),
              (float)S(14), Col::Card(), Col::Border());

    float x = (float)g.rcHeader.left + (float)S(20);
    float y = (float)g.rcHeader.top;
    DrawTextLine(gfx, L"ВЫБРАННАЯ ВЕРСИЯ", g.fTiny, Col::Dim(),
                 Gdiplus::RectF(x, y + (float)S(10), 300.0f, 16.0f));

    const VersionEntry* sel = nullptr;
    for (const auto& v : g.versions) {
        if (v.id == g.selectedId) {
            sel = &v;
            break;
        }
    }

    float maxNameW = (float)(g.rcHeader.right - g.rcHeader.left) - (float)S(350);
    if (!sel) {
        DrawTextLine(gfx, L"Выберите версию слева", g.fH1, Col::Muted(),
                     Gdiplus::RectF(x, y + (float)S(29), maxNameW, 34.0f));
        return;
    }

    DrawTextLine(gfx, sel->id, g.fH1, Col::Text(),
                 Gdiplus::RectF(x, y + (float)S(28), maxNameW, 34.0f));
    float nameW = std::min(maxNameW, MeasureText(gfx, sel->id, g.fH1));

    std::wstring chipText = TypeChipText(sel->type);
    float chipW = MeasureText(gfx, chipText, g.fTiny) + (float)S(20);
    Gdiplus::RectF chip(x + nameW + (float)S(12), y + (float)S(37), chipW, (float)S(20));
    FillRound(gfx, chip, (float)S(6), TypeChipBg(sel->type));
    DrawTextLine(gfx, chipText, g.fTiny, TypeChipColor(sel->type), chip,
                 Gdiplus::StringAlignmentCenter);

    std::wstring date = TypeLabel(sel->type) + L" · " + FormatRuDate(ToUtf8(sel->releaseTime));
    DrawTextLine(gfx, date, g.fSmall, Col::Muted(),
                 Gdiplus::RectF(x, y + (float)S(63),
                                (float)(g.rcHeader.right - g.rcHeader.left) - (float)S(200),
                                18.0f));
    if (g.installed.count(sel->id)) {
        float dateW = MeasureText(gfx, date, g.fSmall);
        Gdiplus::SolidBrush dot(Col::Accent());
        gfx.FillEllipse(&dot, x + dateW + (float)S(10), y + (float)S(69), (float)S(6),
                        (float)S(6));
        DrawTextLine(gfx, L"установлена", g.fSmall, Col::Accent(),
                     Gdiplus::RectF(x + dateW + (float)S(22), y + (float)S(63), 140.0f, 18.0f));
    }
}

void PaintSettings(Gdiplus::Graphics& gfx) {
    FillRound(gfx, Gdiplus::RectF((float)g.rcSettingsCard.left, (float)g.rcSettingsCard.top,
                                  (float)(g.rcSettingsCard.right - g.rcSettingsCard.left),
                                  (float)(g.rcSettingsCard.bottom - g.rcSettingsCard.top)),
              (float)S(14), Col::Card(), Col::Border());

    float x = (float)g.rcSettingsCard.left + (float)S(20);
    float y = (float)g.rcSettingsCard.top;
    DrawTextLine(gfx, L"Настройки запуска", g.fH2, Col::Text(),
                 Gdiplus::RectF(x, y + (float)S(15), 300.0f, 24.0f));
    DrawTextLine(gfx, L"офлайн-аккаунт", g.fTiny, Col::Dim(),
                 Gdiplus::RectF((float)g.rcSettingsCard.right - (float)S(150), y + (float)S(19),
                                130.0f, 16.0f),
                 Gdiplus::StringAlignmentFar);

    auto label = [&](const std::wstring& text, const RECT& edit, const std::wstring& hint) {
        float lx = (float)edit.left;
        float ly = (float)edit.top - (float)S(21);
        DrawTextLine(gfx, text, g.fSmall, Col::Muted(), Gdiplus::RectF(lx, ly, 220.0f, 17.0f));
        if (!hint.empty()) {
            float w = MeasureText(gfx, text, g.fSmall);
            DrawTextLine(gfx, hint, g.fTiny, Col::Dim(),
                         Gdiplus::RectF(lx + w + (float)S(8), ly + 1.0f, (float)S(340), 16.0f));
        }
    };

    label(L"Никнейм в игре", g.rcUser, L"3–16 символов: A–Z, 0–9, _");
    label(L"Оперативная память", g.rcRam, L"");
    label(L"Java", g.rcJava, L"необязательно — скачается автоматически");
    label(L"Папка игры", g.rcGameDir, L"");

    DrawTextLine(gfx, L"МБ", g.fSmall, Col::Dim(),
                 Gdiplus::RectF((float)g.rcRam.right + (float)S(10),
                                (float)g.rcRam.top, 60.0f,
                                (float)(g.rcRam.bottom - g.rcRam.top)));

    DrawInputFrame(gfx, RECT{g.rcUser.left - 1, g.rcUser.top - 1, g.rcUser.right + 1,
                             g.rcUser.bottom + 1},
                   g.focusedEdit == g.hUser);
    DrawInputFrame(gfx, RECT{g.rcRam.left - 1, g.rcRam.top - 1, g.rcRam.right + 1,
                             g.rcRam.bottom + 1},
                   g.focusedEdit == g.hRam);
    DrawInputFrame(gfx, RECT{g.rcJava.left - 1, g.rcJava.top - 1, g.rcJava.right + 1,
                             g.rcJava.bottom + 1},
                   g.focusedEdit == g.hJava);
    DrawInputFrame(gfx, RECT{g.rcGameDir.left - 1, g.rcGameDir.top - 1, g.rcGameDir.right + 1,
                             g.rcGameDir.bottom + 1},
                   g.focusedEdit == g.hGameDir);
}

void PaintProgress(Gdiplus::Graphics& gfx) {
    float x = (float)g.rcProgress.left;
    float y = (float)g.rcProgress.top;
    float w = (float)(g.rcProgress.right - g.rcProgress.left);
    float h = (float)(g.rcProgress.bottom - g.rcProgress.top);
    FillRound(gfx, Gdiplus::RectF(x, y, w, h), h * 0.5f, Col::Rgb(36, 41, 48));

    int pct = std::clamp(g.progress, 0, 100);
    if (pct > 0) {
        float fillW = std::max(h, w * (float)pct / 100.0f);
        Gdiplus::GraphicsPath path;
        AddRoundRect(path, Gdiplus::RectF(x, y, fillW, h), h * 0.5f);
        Gdiplus::LinearGradientBrush brush(Gdiplus::PointF(x, y), Gdiplus::PointF(x + fillW, y),
                                           Col::AccentLight(), Col::Accent());
        gfx.FillPath(&brush, &path);
    }

    std::wstring status = g.status;
    if (status.empty()) status = L"Готово к запуску";
    DrawTextLine(gfx, status, g.fSmall, g.statusError ? Col::Danger() : Col::Muted(),
                 Gdiplus::RectF((float)g.rcStatus.left, (float)g.rcStatus.top,
                                (float)(g.rcStatus.right - g.rcStatus.left) - 70.0f,
                                (float)(g.rcStatus.bottom - g.rcStatus.top)));
    wchar_t buf[16];
    swprintf_s(buf, L"%d%%", pct);
    DrawTextLine(gfx, buf, g.fSmallBold, pct > 0 ? Col::Accent() : Col::Dim(),
                 Gdiplus::RectF((float)g.rcStatus.right - 64.0f, (float)g.rcStatus.top, 64.0f,
                                (float)(g.rcStatus.bottom - g.rcStatus.top)),
                 Gdiplus::StringAlignmentFar);
}

void PaintLogCard(Gdiplus::Graphics& gfx) {
    FillRound(gfx, Gdiplus::RectF((float)g.rcLogCard.left, (float)g.rcLogCard.top,
                                  (float)(g.rcLogCard.right - g.rcLogCard.left),
                                  (float)(g.rcLogCard.bottom - g.rcLogCard.top)),
              (float)S(14), Col::Card(), Col::Border());
    DrawTextLine(gfx, L"ЖУРНАЛ", g.fTiny, Col::Dim(),
                 Gdiplus::RectF((float)g.rcLogCard.left + (float)S(14),
                                (float)g.rcLogCard.top + (float)S(9), 200.0f, 16.0f));
}

void PaintMain(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

    Gdiplus::Graphics gfx(mem);
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gfx.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::LinearGradientBrush bg(Gdiplus::Point(0, 0), Gdiplus::Point(0, rc.bottom),
                                    Col::BgTop(), Col::BgBottom());
    gfx.FillRectangle(&bg, 0, 0, rc.right, rc.bottom);

    PaintSidebar(gfx);
    PaintHeader(gfx);
    PaintSettings(gfx);
    PaintProgress(gfx);
    PaintLogCard(gfx);

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

void RefreshInstalled() {
    g.installed.clear();
    if (g.cfg.gameDir.empty()) return;
    for (const auto& v : g.versions) {
        if (IsVersionInstalled(g.cfg.gameDir, v.id)) g.installed.insert(v.id);
    }
}

std::wstring ReadInheritedVersion(const std::wstring& versionId) {
    if (versionId.empty()) return {};
    std::wstring path =
        JoinPath(g.cfg.gameDir, L"versions\\" + versionId + L"\\" + versionId + L".json");
    std::vector<uint8_t> data;
    if (!ReadFileBytes(path, data) || data.empty()) return {};
    try {
        auto doc = nlohmann::json::parse(std::string(data.begin(), data.end()));
        if (doc.contains("inheritsFrom") && doc["inheritsFrom"].is_string())
            return ToWide(doc["inheritsFrom"].get<std::string>());
    } catch (...) {
    }
    return {};
}

std::wstring BaseGameVersionForSelected() {
    if (g.selectedId.empty()) return {};
    std::wstring parent = ReadInheritedVersion(g.selectedId);
    return parent.empty() ? g.selectedId : parent;
}

std::wstring VersionTypeById(const std::wstring& id) {
    for (const auto& version : g.versions)
        if (version.id == id) return version.type;
    return {};
}

// Fabric supports Minecraft 1.14 and newer. Old beta/alpha and pre-1.14
// releases have no Fabric loader, so mods cannot be installed for them.
bool FabricSupportsVersion(const std::wstring& id, const std::wstring& type) {
    if (id.empty()) return false;
    if (type == L"old_beta" || type == L"old_alpha") return false;
    if (id[0] == L'a' || id[0] == L'b') return false;
    if (id.size() >= 3 && id[0] == L'1' && id[1] == L'.' && id[2] >= L'0' &&
        id[2] <= L'9') {
        int minor = 0;
        size_t i = 2;
        while (i < id.size() && id[i] >= L'0' && id[i] <= L'9') {
            minor = minor * 10 + (id[i] - L'0');
            ++i;
        }
        return minor >= 14;
    }
    return true;
}

void SelectVersionById(const std::wstring& id) {
    for (const auto& version : g.versions) {
        if (version.id != id) continue;
        g.selectedId = id;
        g.cfg.lastVersion = id;
        UpdatePlayButton();
        InvalidateRect(g.hList, nullptr, FALSE);
        InvalidateRect(g.hwnd, &g.rcHeader, FALSE);
        return;
    }
}

void AddFabricProfileEntry(const std::wstring& profileId) {
    if (profileId.empty()) return;
    for (const auto& version : g.versions) {
        if (version.id == profileId) {
            SelectVersionById(profileId);
            return;
        }
    }

    std::wstring path =
        JoinPath(g.cfg.gameDir, L"versions\\" + profileId + L"\\" + profileId + L".json");
    std::vector<uint8_t> data;
    if (!ReadFileBytes(path, data) || data.empty()) return;
    std::wstring releaseTime;
    try {
        auto doc = nlohmann::json::parse(std::string(data.begin(), data.end()));
        if (doc.contains("releaseTime") && doc["releaseTime"].is_string())
            releaseTime = ToWide(doc["releaseTime"].get<std::string>());
    } catch (...) {
        return;
    }

    VersionEntry entry;
    entry.id = profileId;
    entry.type = L"fabric";
    entry.releaseTime = releaseTime.empty() ? L"2026-01-01T00:00:00+00:00" : releaseTime;
    g.versions.insert(g.versions.begin(), entry);
    RefreshInstalled();
    SelectVersionById(profileId);
    InvalidateRect(g.hList, nullptr, FALSE);
    InvalidateRect(g.hwnd, &g.rcHeader, FALSE);
}

void DiscoverLoaderProfiles() {
    std::wstring versionsDir = JoinPath(g.cfg.gameDir, L"versions");
    if (!DirExists(versionsDir)) return;
    std::set<std::wstring> known;
    for (const auto& version : g.versions) known.insert(ToLower(version.id));

    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(JoinPath(versionsDir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring id = fd.cFileName;
        if (!known.insert(ToLower(id)).second) continue;
        std::wstring path = JoinPath(versionsDir, id + L"\\" + id + L".json");
        std::vector<uint8_t> data;
        if (!ReadFileBytes(path, data) || data.empty()) continue;
        try {
            auto doc = nlohmann::json::parse(std::string(data.begin(), data.end()));
            if (!doc.contains("inheritsFrom") || !doc["inheritsFrom"].is_string()) continue;
            std::wstring mainClass =
                doc.contains("mainClass") && doc["mainClass"].is_string()
                    ? ToWide(doc["mainClass"].get<std::string>())
                    : std::wstring();
            if (!ContainsNoCase(mainClass, L"fabric")) continue;
            VersionEntry entry;
            entry.id = id;
            entry.type = L"fabric";
            entry.releaseTime = doc.contains("releaseTime") && doc["releaseTime"].is_string()
                                    ? ToWide(doc["releaseTime"].get<std::string>())
                                    : L"2026-01-01T00:00:00+00:00";
            g.versions.insert(g.versions.begin(), entry);
        } catch (...) {
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    RefreshInstalled();
}

void ApplyControlFonts() {
    HWND edits[] = {g.hSearch, g.hUser, g.hRam, g.hJava, g.hGameDir,
                    g_mods.hSearch, g_srv.hName, g_srv.hPort, g_srv.hPlayers,
                    g_srv.hRam, g_srv.hMotd};
    for (HWND h : edits)
        if (h) SendMessageW(h, WM_SETFONT, (WPARAM)g.hFontBody, TRUE);
    if (g.hLog) SendMessageW(g.hLog, WM_SETFONT, (WPARAM)g.hFontLog, TRUE);
    if (g_mods.hList) SendMessageW(g_mods.hList, WM_SETFONT, (WPARAM)g.hFontBody, TRUE);
    if (g_srv.hLog) SendMessageW(g_srv.hLog, WM_SETFONT, (WPARAM)g.hFontLog, TRUE);
}

void StartManifestLoad() {
    if (g.manifestLoading) return;
    g.manifestLoading = true;
    g.statusError = false;
    g.status = L"Обновление списка версий...";
    if (g.hRefresh) EnableWindow(g.hRefresh, FALSE);
    AppendLogLine(L"Получение списка версий с launchermeta.mojang.com...");
    InvalidateRect(g.hwnd, nullptr, FALSE);

    HWND target = g.hwnd;
    std::wstring root = Trim(GetEditText(g.hGameDir));
    if (root.empty()) root = DefaultGameDir();

    std::thread([target, root]() {
        auto* res = new ManifestResult();
        try {
            UiProgress p;
            p.target = target;
            res->versions = FetchVersionManifest(root, p);
        } catch (const std::exception& e) {
            res->error = ToWide(e.what());
        } catch (...) {
            res->error = L"Неизвестная ошибка";
        }
        if (!PostMessageW(target, WM_APP_MANIFEST, 0, (LPARAM)res)) delete res;
    }).detach();
}

void StartInstall() {
    if (g.busy) return;
    if (g.selectedId.empty()) {
        MessageBoxW(g.hwnd, L"Сначала выберите версию в списке слева.", L"GrassLauncher",
                    MB_ICONINFORMATION);
        return;
    }

    std::wstring username = Trim(GetEditText(g.hUser));
    if (!IsValidUsername(username)) {
        MessageBoxW(g.hwnd,
                    L"Никнейм должен содержать от 3 до 16 символов: латинские буквы, цифры и "
                    L"подчёркивание.",
                    L"Некорректный никнейм", MB_ICONWARNING);
        SetFocus(g.hUser);
        return;
    }

    int ram = g.cfg.ramMb;
    std::wstring ramText = Trim(GetEditText(g.hRam));
    if (!ramText.empty()) {
        wchar_t* end = nullptr;
        long value = wcstol(ramText.c_str(), &end, 10);
        if (end && *end == L'\0') ram = (int)value;
    }
    if (ram < 512 || ram > 65536) {
        MessageBoxW(g.hwnd, L"Оперативная память должна быть от 512 до 65536 МБ.", L"GrassLauncher",
                    MB_ICONWARNING);
        SetFocus(g.hRam);
        return;
    }

    std::wstring gameDir = Trim(GetEditText(g.hGameDir));
    if (gameDir.empty()) gameDir = DefaultGameDir();
    std::wstring javaPath = Trim(GetEditText(g.hJava));

    g.cfg.username = username;
    g.cfg.ramMb = ram;
    g.cfg.gameDir = gameDir;
    g.cfg.javaPath = javaPath;

    if (!EnsureDir(gameDir)) {
        MessageBoxW(g.hwnd, L"Не удалось создать папку игры. Проверьте путь.", L"GrassLauncher",
                    MB_ICONERROR);
        return;
    }

    LaunchRequest req;
    req.gameRoot = gameDir;
    req.versionId = g.selectedId;
    req.username = username;
    req.javaPath = javaPath;
    req.ramMb = ram;
    for (const auto& v : g.versions) {
        if (v.id == g.selectedId) {
            req.versionUrl = v.url;
            break;
        }
    }

    g.busy = true;
    g.progress = 0;
    g.status = L"Подготовка...";
    g.statusError = false;
    UpdatePlayButton();
    if (g.hRefresh) EnableWindow(g.hRefresh, FALSE);
    AppendLogLine(L"Запуск версии " + g.selectedId + L" для игрока " + username);
    InvalidateRect(g.hwnd, nullptr, FALSE);
    SaveConfig();

    HWND target = g.hwnd;
    std::thread([req, target]() {
        UiProgress p;
        p.target = target;
        std::wstring error;
        try {
            InstallAndLaunch(req, p);
        } catch (const std::exception& e) {
            error = ToWide(e.what());
        } catch (...) {
            error = L"Неизвестная ошибка";
        }
        auto* payload = new std::wstring(error);
        if (!PostMessageW(target, WM_APP_TASK_DONE, 0, (LPARAM)payload)) delete payload;
    }).detach();
}

void BrowseJava() {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dlg)))) {
        MessageBoxW(g.hwnd, L"Не удалось открыть диалог выбора файла.", L"GrassLauncher",
                    MB_ICONERROR);
        return;
    }
    COMDLG_FILTERSPEC filter[] = {{L"Java", L"javaw.exe;java.exe"}, {L"Все файлы", L"*.*"}};
    dlg->SetFileTypes(2, filter);
    dlg->SetTitle(L"Выберите java.exe или javaw.exe");
    if (SUCCEEDED(dlg->Show(g.hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                g.cfg.javaPath = path;
                SetEditText(g.hJava, path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
}

void BrowseGameDir() {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dlg)))) {
        MessageBoxW(g.hwnd, L"Не удалось открыть диалог выбора папки.", L"GrassLauncher",
                    MB_ICONERROR);
        return;
    }
    DWORD options = 0;
    dlg->GetOptions(&options);
    dlg->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"Выберите папку игры");
    if (SUCCEEDED(dlg->Show(g.hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                g.cfg.gameDir = path;
                SetEditText(g.hGameDir, path);
                RefreshInstalled();
                InvalidateRect(g.hList, nullptr, FALSE);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
}

void OpenGameFolder() {
    std::wstring dir = Trim(GetEditText(g.hGameDir));
    if (dir.empty()) dir = DefaultGameDir();
    EnsureDir(dir);
    ShellExecuteW(g.hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void FitWindowToMonitor(HWND hwnd, int width, int height) {
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return;
    int workW = mi.rcWork.right - mi.rcWork.left;
    int workH = mi.rcWork.bottom - mi.rcWork.top;
    width = std::min(width, workW);
    height = std::min(height, workH);
    int x = mi.rcWork.left + (workW - width) / 2;
    int y = mi.rcWork.top + (workH - height) / 2;
    SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

void ToggleSnapshots() {
    g.cfg.showSnapshots = SendMessageW(g.hSnapshots, BM_GETCHECK, 0, 0) == BST_CHECKED;
    auto list = FilteredIndices();
    bool visible = false;
    for (int i : list)
        if (g.versions[(size_t)i].id == g.selectedId) visible = true;
    if (!visible && !list.empty()) {
        g.selectedId = g.versions[(size_t)list.front()].id;
        g.cfg.lastVersion = g.selectedId;
    }
    InvalidateRect(g.hList, nullptr, FALSE);
    InvalidateRect(g.hwnd, &g.rcHeader, FALSE);
    UpdatePlayButton();
}

// ---------------------------------------------------------------------------
// Mods window
// ---------------------------------------------------------------------------

const wchar_t* kModsClass = L"GrassModsWindow";
const wchar_t* kServerClass = L"GrassServerWindow";

void DrawBulb(Gdiplus::Graphics& gfx, const Gdiplus::RectF& r, const Gdiplus::Color& color) {
    float cx = r.X + r.Width * 0.5f;
    float cy = r.Y + r.Height * 0.42f;
    float radius = std::min(r.Width, r.Height) * 0.26f;
    Gdiplus::Pen pen(color, 2.0f);
    gfx.DrawEllipse(&pen, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    gfx.DrawLine(&pen, cx - radius * 0.55f, cy + radius * 0.82f, cx + radius * 0.55f,
                 cy + radius * 0.82f);
    gfx.DrawLine(&pen, cx - radius * 0.42f, cy + radius * 1.12f, cx + radius * 0.42f,
                 cy + radius * 1.12f);
    gfx.DrawLine(&pen, cx - radius * 0.22f, cy + radius * 1.42f, cx + radius * 0.22f,
                 cy + radius * 1.42f);
    Gdiplus::Pen ray(color, 1.6f);
    gfx.DrawLine(&ray, cx, cy - radius * 1.55f, cx, cy - radius * 1.95f);
    gfx.DrawLine(&ray, cx - radius * 1.35f, cy - radius * 0.55f, cx - radius * 1.70f,
                 cy - radius * 0.80f);
    gfx.DrawLine(&ray, cx + radius * 1.35f, cy - radius * 0.55f, cx + radius * 1.70f,
                 cy - radius * 0.80f);
}

struct ModsRangeProgress : IProgress {
    HWND target = nullptr;
    int start = 0;
    int end = 100;

    void Log(const std::wstring& line) override {
        if (!target) return;
        auto* copy = new std::wstring(line);
        if (!PostMessageW(target, WM_APP_LOG, 0, (LPARAM)copy)) delete copy;
    }
    void Status(const std::wstring& text) override {
        if (!target) return;
        auto* copy = new std::wstring(text);
        if (!PostMessageW(target, WM_APP_MODS_STATUS, 0, (LPARAM)copy)) delete copy;
    }
    void Percent(int percent) override {
        if (!target) return;
        percent = std::clamp(percent, 0, 100);
        int value = start + (end - start) * percent / 100;
        PostMessageW(target, WM_APP_MODS_PROGRESS, (WPARAM)value, 0);
    }
};

void UpdateModsButtons() {
    if (!g_mods.hwnd) return;
    if (g_mods.hFind) EnableWindow(g_mods.hFind, (!g_mods.loading && !g_mods.installing) ? TRUE : FALSE);
    if (g_mods.hInstall)
        EnableWindow(g_mods.hInstall,
                     (g_mods.selected >= 0 && !g_mods.loading && !g_mods.installing) ? TRUE : FALSE);
    if (g_mods.hFabric) EnableWindow(g_mods.hFabric, (!g_mods.installing) ? TRUE : FALSE);
    if (g_mods.hFabric)
        ShowWindow(g_mods.hFabric, g_mods.fabricInstalled ? SW_HIDE : SW_SHOW);
}

void LayoutModsWindow() {
    if (!g_mods.hwnd) return;
    RECT rc{};
    GetClientRect(g_mods.hwnd, &rc);
    int cw = rc.right;
    int ch = rc.bottom;
    int m = S(18);
    g_mods.rcHeader = {m, m, cw - m, m + S(64)};
    int searchTop = m + S(72);
    g_mods.rcSearch = {m, searchTop, cw - m - S(104), searchTop + S(36)};
    if (g_mods.hSearch)
        MoveWindow(g_mods.hSearch, g_mods.rcSearch.left, g_mods.rcSearch.top,
                   g_mods.rcSearch.right - g_mods.rcSearch.left,
                   g_mods.rcSearch.bottom - g_mods.rcSearch.top, TRUE);
    if (g_mods.hFind)
        MoveWindow(g_mods.hFind, cw - m - S(96), searchTop, S(96), S(36), TRUE);

    int bannerTop = g_mods.rcSearch.bottom + S(12);
    g_mods.rcFabric = {m, bannerTop, cw - m, bannerTop + S(52)};
    if (g_mods.hFabric)
        MoveWindow(g_mods.hFabric, g_mods.rcFabric.right - S(184),
                   g_mods.rcFabric.top + S(10), S(172), S(32), TRUE);

    int top = g_mods.rcFabric.bottom + S(12);
    int bottom = ch - S(82);
    int listW = std::max(S(330), (cw - 3 * m) * 52 / 100);
    g_mods.rcList = {m, top, m + listW, bottom};
    g_mods.rcDetails = {g_mods.rcList.right + S(12), top, cw - m, bottom};
    if (g_mods.hList)
        MoveWindow(g_mods.hList, g_mods.rcList.left, g_mods.rcList.top,
                   g_mods.rcList.right - g_mods.rcList.left,
                   g_mods.rcList.bottom - g_mods.rcList.top, TRUE);

    if (g_mods.hInstall)
        MoveWindow(g_mods.hInstall, g_mods.rcDetails.right - S(150),
                   g_mods.rcDetails.bottom - S(48), S(138), S(36), TRUE);
    if (g_mods.hOpen)
        MoveWindow(g_mods.hOpen, g_mods.rcDetails.left + S(14),
                   g_mods.rcDetails.bottom - S(48), S(150), S(36), TRUE);

    g_mods.rcProgress = {m, ch - S(24), cw - m, ch - S(18)};
    g_mods.rcStatus = {m, ch - S(17), cw - m, ch - S(1)};
    InvalidateRect(g_mods.hwnd, nullptr, FALSE);
}

void StartModsSearch() {
    if (!g_mods.hwnd || g_mods.loading) return;
    g_mods.loading = true;
    g_mods.statusError = false;
    g_mods.status = L"Поиск модов на Modrinth...";
    g_mods.progress = 0;
    UpdateModsButtons();
    InvalidateRect(g_mods.hwnd, nullptr, FALSE);

    HWND target = g_mods.hwnd;
    std::wstring query = GetEditText(g_mods.hSearch);
    std::wstring gameVersion = g_mods.gameVersion;
    std::thread([target, query, gameVersion]() {
        auto* result = new ModsSearchResult();
        try {
            ModsRangeProgress progress;
            progress.target = target;
            result->hits = SearchMods(query, gameVersion, 30, progress);
        } catch (const std::exception& e) {
            result->error = ToWide(e.what());
        } catch (...) {
            result->error = L"Неизвестная ошибка поиска";
        }
        if (!PostMessageW(target, WM_APP_MODS_SEARCH_DONE, 0, (LPARAM)result)) delete result;
    }).detach();
}

void StartModInstall() {
    if (!g_mods.hwnd || g_mods.installing) return;
    if (g_mods.selected < 0 || g_mods.selected >= (int)g_mods.hits.size()) return;
    const ModSearchHit hit = g_mods.hits[(size_t)g_mods.selected];
    if (g_mods.gameVersion.empty()) {
        MessageBoxW(g_mods.hwnd, L"Сначала выберите версию игры в главном окне.", L"Моды",
                    MB_ICONINFORMATION);
        return;
    }

    g_mods.installing = true;
    g_mods.progress = 0;
    g_mods.statusError = false;
    g_mods.status = L"Установка: " + hit.title;
    UpdateModsButtons();
    InvalidateRect(g_mods.hwnd, nullptr, FALSE);

    HWND target = g_mods.hwnd;
    std::wstring gameRoot = g_mods.gameDir;
    std::wstring gameVersion = g_mods.gameVersion;
    std::wstring projectId = hit.projectId;
    std::wstring title = hit.title;
    std::thread([target, gameRoot, gameVersion, projectId, title]() {
        auto* result = new ModsInstallResult();
        try {
            std::wstring fabricId = FindFabricProfile(gameRoot, gameVersion);
            if (fabricId.empty()) {
                ModsRangeProgress fabricProgress;
                fabricProgress.target = target;
                fabricProgress.start = 0;
                fabricProgress.end = 35;
                fabricId = EnsureFabric(gameRoot, gameVersion, fabricProgress);
            }
            ModsRangeProgress modProgress;
            modProgress.target = target;
            modProgress.start = 35;
            modProgress.end = 100;
            auto files = InstallMod(gameRoot, projectId, gameVersion, modProgress);
            result->ok = true;
            result->fabricId = fabricId;
            result->message = L"Мод «" + title + L"» установлен. Файлов: " +
                              std::to_wstring(files.size()) + L".";
        } catch (const std::exception& e) {
            result->message = ToWide(e.what());
        } catch (...) {
            result->message = L"Неизвестная ошибка установки";
        }
        if (!PostMessageW(target, WM_APP_MODS_INSTALL_DONE, 0, (LPARAM)result)) delete result;
    }).detach();
}

void StartFabricOnly() {
    if (!g_mods.hwnd || g_mods.installing) return;
    g_mods.installing = true;
    g_mods.progress = 0;
    g_mods.statusError = false;
    g_mods.status = L"Установка Fabric...";
    UpdateModsButtons();
    InvalidateRect(g_mods.hwnd, nullptr, FALSE);

    HWND target = g_mods.hwnd;
    std::wstring gameRoot = g_mods.gameDir;
    std::wstring gameVersion = g_mods.gameVersion;
    std::thread([target, gameRoot, gameVersion]() {
        auto* result = new ModsInstallResult();
        result->fabricOnly = true;
        try {
            ModsRangeProgress progress;
            progress.target = target;
            result->fabricId = EnsureFabric(gameRoot, gameVersion, progress);
            result->ok = true;
            result->message = L"Fabric установлен: " + result->fabricId;
        } catch (const std::exception& e) {
            result->message = ToWide(e.what());
        } catch (...) {
            result->message = L"Неизвестная ошибка установки Fabric";
        }
        if (!PostMessageW(target, WM_APP_MODS_FABRIC_DONE, 0, (LPARAM)result)) delete result;
    }).detach();
}

void PaintModsWindow(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

    Gdiplus::Graphics gfx(mem);
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gfx.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    Gdiplus::LinearGradientBrush bg(Gdiplus::Point(0, 0), Gdiplus::Point(0, rc.bottom),
                                    Col::BgTop(), Col::BgBottom());
    gfx.FillRectangle(&bg, 0, 0, rc.right, rc.bottom);

    float x = (float)g_mods.rcHeader.left;
    float y = (float)g_mods.rcHeader.top;
    DrawBulb(gfx, Gdiplus::RectF(x, y + (float)S(4), (float)S(30), (float)S(30)), Col::Accent());
    DrawTextLine(gfx, L"Моды", g.fH1, Col::Text(),
                 Gdiplus::RectF(x + (float)S(40), y - 2.0f, 300.0f, 34.0f));
    DrawTextLine(gfx, L"Modrinth · Fabric · " + g_mods.gameVersion, g.fSmall, Col::Muted(),
                 Gdiplus::RectF(x + (float)S(40), y + (float)S(29), 500.0f, 18.0f));

    DrawInputFrame(gfx,
                   RECT{g_mods.rcSearch.left - 1, g_mods.rcSearch.top - 1,
                        g_mods.rcSearch.right + 1, g_mods.rcSearch.bottom + 1},
                   GetFocus() == g_mods.hSearch);

    FillRound(gfx,
              Gdiplus::RectF((float)g_mods.rcFabric.left, (float)g_mods.rcFabric.top,
                             (float)(g_mods.rcFabric.right - g_mods.rcFabric.left),
                             (float)(g_mods.rcFabric.bottom - g_mods.rcFabric.top)),
              (float)S(10), g_mods.fabricInstalled ? Col::ReleaseBg() : Col::ChipBg(),
              Col::Border());
    if (g_mods.fabricInstalled) {
        DrawTextLine(gfx, L"Fabric установлен", g.fBodyBold, Col::Accent(),
                     Gdiplus::RectF((float)g_mods.rcFabric.left + (float)S(14),
                                    (float)g_mods.rcFabric.top + (float)S(7), 300.0f, 20.0f));
        DrawTextLine(gfx, g_mods.fabricId, g.fTiny, Col::Muted(),
                     Gdiplus::RectF((float)g_mods.rcFabric.left + (float)S(14),
                                    (float)g_mods.rcFabric.top + (float)S(27), 520.0f, 16.0f));
    } else {
        DrawTextLine(gfx, L"Для модов нужен Fabric", g.fBodyBold, Col::Text(),
                     Gdiplus::RectF((float)g_mods.rcFabric.left + (float)S(14),
                                    (float)g_mods.rcFabric.top + (float)S(7), 320.0f, 20.0f));
        DrawTextLine(gfx, L"Он установится автоматически при первом моде или по кнопке справа.",
                     g.fTiny, Col::Muted(),
                     Gdiplus::RectF((float)g_mods.rcFabric.left + (float)S(14),
                                    (float)g_mods.rcFabric.top + (float)S(27), 520.0f, 16.0f));
    }

    FillRound(gfx,
              Gdiplus::RectF((float)g_mods.rcDetails.left, (float)g_mods.rcDetails.top,
                             (float)(g_mods.rcDetails.right - g_mods.rcDetails.left),
                             (float)(g_mods.rcDetails.bottom - g_mods.rcDetails.top)),
              (float)S(12), Col::Card(), Col::Border());
    if (g_mods.selected >= 0 && g_mods.selected < (int)g_mods.hits.size()) {
        const ModSearchHit& hit = g_mods.hits[(size_t)g_mods.selected];
        float dx = (float)g_mods.rcDetails.left + (float)S(16);
        float dy = (float)g_mods.rcDetails.top + (float)S(14);
        float dw = (float)(g_mods.rcDetails.right - g_mods.rcDetails.left) - (float)S(32);
        DrawTextLine(gfx, hit.title, g.fH2, Col::Text(), Gdiplus::RectF(dx, dy, dw, 26.0f));
        DrawTextLine(gfx, L"Автор: " + hit.author + L"  ·  " + FormatInt(hit.downloads) +
                              L" загрузок",
                     g.fTiny, Col::Muted(), Gdiplus::RectF(dx, dy + 27.0f, dw, 16.0f));

        std::wstring tags;
        for (size_t i = 0; i < hit.categories.size() && i < 5; ++i) {
            if (!tags.empty()) tags += L" · ";
            tags += hit.categories[i];
        }
        if (!tags.empty())
            DrawTextLine(gfx, tags, g.fTiny, Col::Dim(),
                         Gdiplus::RectF(dx, dy + 46.0f, dw, 16.0f));

        Gdiplus::RectF descRect(dx, dy + 72.0f, dw,
                                (float)g_mods.rcDetails.bottom - dy - 72.0f - (float)S(64));
        if (descRect.Height > 20.0f) {
            Gdiplus::StringFormat fmt;
            fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisWord);
            fmt.SetFormatFlags(Gdiplus::StringFormatFlagsLineLimit);
            Gdiplus::SolidBrush brush(Col::Muted());
            gfx.DrawString(hit.description.c_str(), (INT)hit.description.size(), g.fSmall,
                           descRect, &fmt, &brush);
        }
    } else {
        DrawTextLine(gfx, L"Выберите мод из списка", g.fBody, Col::Muted(),
                     Gdiplus::RectF((float)g_mods.rcDetails.left + (float)S(16),
                                    (float)g_mods.rcDetails.top + (float)S(20),
                                    (float)(g_mods.rcDetails.right - g_mods.rcDetails.left) -
                                        (float)S(32),
                                    24.0f));
    }

    float px = (float)g_mods.rcProgress.left;
    float py = (float)g_mods.rcProgress.top;
    float pw = (float)(g_mods.rcProgress.right - g_mods.rcProgress.left);
    float ph = (float)(g_mods.rcProgress.bottom - g_mods.rcProgress.top);
    FillRound(gfx, Gdiplus::RectF(px, py, pw, ph), ph * 0.5f, Col::Rgb(36, 41, 48));
    int pct = std::clamp(g_mods.progress, 0, 100);
    if (pct > 0)
        FillRound(gfx, Gdiplus::RectF(px, py, std::max(ph, pw * (float)pct / 100.0f), ph),
                  ph * 0.5f, Col::Accent());
    DrawTextLine(gfx, g_mods.status, g.fSmall, g_mods.statusError ? Col::Danger() : Col::Muted(),
                 Gdiplus::RectF((float)g_mods.rcStatus.left, (float)g_mods.rcStatus.top,
                                (float)(g_mods.rcStatus.right - g_mods.rcStatus.left) - 60.0f,
                                (float)(g_mods.rcStatus.bottom - g_mods.rcStatus.top)));
    wchar_t buf[16];
    swprintf_s(buf, L"%d%%", pct);
    DrawTextLine(gfx, buf, g.fSmallBold, pct > 0 ? Col::Accent() : Col::Dim(),
                 Gdiplus::RectF((float)g_mods.rcStatus.right - 56.0f,
                                (float)g_mods.rcStatus.top, 56.0f,
                                (float)(g_mods.rcStatus.bottom - g_mods.rcStatus.top)),
                 Gdiplus::StringAlignmentFar);

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK ModsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_mods.hwnd = hwnd;
            g_mods.hSearch = CreateEditControl(hwnd, ID_MODS_SEARCH, 0, L"Поиск модов...");
            g_mods.hFind = CreateButton(hwnd, ID_MODS_FIND, L"Найти", BtnKind::Secondary, 96, 36);
            g_mods.hList = CreateWindowExW(
                0, L"LISTBOX", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY |
                    LBS_OWNERDRAWFIXED | LBS_NOINTEGRALHEIGHT,
                0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_MODS_LIST, g.inst, nullptr);
            g_mods.hInstall =
                CreateButton(hwnd, ID_MODS_INSTALL, L"Установить", BtnKind::Accent, 138, 36);
            g_mods.hFabric =
                CreateButton(hwnd, ID_MODS_FABRIC, L"Установить Fabric", BtnKind::Secondary, 172, 32);
            g_mods.hOpen =
                CreateButton(hwnd, ID_MODS_OPEN, L"Открыть mods", BtnKind::Ghost, 150, 36);
            if (g_mods.hSearch) SendMessageW(g_mods.hSearch, WM_SETFONT, (WPARAM)g.hFontBody, TRUE);
            if (g_mods.hList) {
                SendMessageW(g_mods.hList, WM_SETFONT, (WPARAM)g.hFontBody, TRUE);
                SetWindowTheme(g_mods.hList, L"DarkMode_Explorer", nullptr);
            }
            SetButtonBackdrop(g_mods.hFind, Col::Card());
            SetButtonBackdrop(g_mods.hFabric, Col::Card());
            SetButtonBackdrop(g_mods.hOpen, Col::Card());
            SetButtonBackdrop(g_mods.hInstall, Col::Card());
            UpdateModsButtons();
            LayoutModsWindow();
            StartModsSearch();
            return 0;
        }
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) LayoutModsWindow();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)lParam;
            if (mmi) {
                mmi->ptMinTrackSize.x = S(760);
                mmi->ptMinTrackSize.y = S(520);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintModsWindow(hwnd);
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(231, 235, 241));
            SetBkColor(hdc, RGB(16, 18, 22));
            return (LRESULT)g.brInput;
        }
        case WM_CTLCOLORLISTBOX: {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(231, 235, 241));
            SetBkColor(hdc, RGB(23, 26, 31));
            return (LRESULT)g.brList;
        }
        case WM_MEASUREITEM: {
            auto* mis = (MEASUREITEMSTRUCT*)lParam;
            if (mis && mis->CtlID == ID_MODS_LIST) {
                mis->itemHeight = (UINT)S(64);
                mis->itemWidth = 0;
            }
            return TRUE;
        }
        case WM_DRAWITEM: {
            auto* dis = (DRAWITEMSTRUCT*)lParam;
            if (!dis || dis->CtlID != ID_MODS_LIST) return FALSE;
            if (dis->itemID == (UINT)-1) return TRUE;
            if (dis->itemID >= g_mods.hits.size()) return TRUE;
            const ModSearchHit& hit = g_mods.hits[dis->itemID];
            RECT item = dis->rcItem;
            Gdiplus::Graphics gfx(dis->hDC);
            gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            gfx.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            bool selected = (int)dis->itemID == g_mods.selected;
            Gdiplus::SolidBrush bg(selected ? Col::SelectedBg() : Col::ListBg());
            gfx.FillRectangle(&bg, (INT)item.left, (INT)item.top,
                              (INT)(item.right - item.left), (INT)(item.bottom - item.top));
            if (selected) {
                Gdiplus::SolidBrush bar(Col::Accent());
                gfx.FillRectangle(&bar, (INT)item.left + 3, (INT)item.top + 10, 3,
                                  (INT)(item.bottom - item.top) - 20);
            }
            float x = (float)item.left + 14.0f;
            float w = (float)(item.right - item.left) - 28.0f;
            DrawTextLine(gfx, hit.title, g.fBodyBold, Col::Text(),
                         Gdiplus::RectF(x, (float)item.top + 5.0f, w, 22.0f));
            DrawTextLine(gfx, hit.description, g.fTiny, Col::Muted(),
                         Gdiplus::RectF(x, (float)item.top + 26.0f, w, 18.0f));
            DrawTextLine(gfx, hit.author + L"  ·  " + FormatInt(hit.downloads) + L" загрузок",
                         g.fTiny, Col::Dim(),
                         Gdiplus::RectF(x, (float)item.top + 44.0f, w, 16.0f));
            Gdiplus::Pen line(Col::Border(), 1.0f);
            gfx.DrawLine(&line, (float)item.left + 8.0f, (float)item.bottom - 1.0f,
                         (float)item.right - 8.0f, (float)item.bottom - 1.0f);
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            switch (id) {
                case ID_MODS_FIND:
                    if (code == BN_CLICKED) StartModsSearch();
                    break;
                case ID_MODS_LIST:
                    if (code == LBN_SELCHANGE) {
                        g_mods.selected = (int)SendMessageW(g_mods.hList, LB_GETCURSEL, 0, 0);
                        UpdateModsButtons();
                        InvalidateRect(hwnd, &g_mods.rcDetails, FALSE);
                    } else if (code == LBN_DBLCLK) {
                        StartModInstall();
                    }
                    break;
                case ID_MODS_INSTALL:
                    if (code == BN_CLICKED) StartModInstall();
                    break;
                case ID_MODS_FABRIC:
                    if (code == BN_CLICKED) StartFabricOnly();
                    break;
                case ID_MODS_OPEN:
                    if (code == BN_CLICKED) {
                        std::wstring dir = JoinPath(g_mods.gameDir, L"mods");
                        EnsureDir(dir);
                        ShellExecuteW(hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }
                    break;
                default:
                    break;
            }
            return 0;
        }
        case WM_APP_MODS_SEARCH_DONE: {
            std::unique_ptr<ModsSearchResult> result(
                reinterpret_cast<ModsSearchResult*>(lParam));
            g_mods.loading = false;
            g_mods.progress = 100;
            g_mods.hits.clear();
            g_mods.selected = -1;
            if (g_mods.hList) SendMessageW(g_mods.hList, LB_RESETCONTENT, 0, 0);
            if (result && result->error.empty()) {
                g_mods.hits = std::move(result->hits);
                for (const auto& hit : g_mods.hits) {
                    if (g_mods.hList)
                        SendMessageW(g_mods.hList, LB_ADDSTRING, 0, (LPARAM)hit.title.c_str());
                }
                if (!g_mods.hits.empty()) {
                    g_mods.selected = 0;
                    if (g_mods.hList) SendMessageW(g_mods.hList, LB_SETCURSEL, 0, 0);
                }
                g_mods.statusError = false;
                g_mods.status = L"Найдено модов: " + std::to_wstring(g_mods.hits.size());
            } else {
                g_mods.statusError = true;
                g_mods.status = result ? result->error : L"Ошибка поиска";
            }
            UpdateModsButtons();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_MODS_INSTALL_DONE: {
            std::unique_ptr<ModsInstallResult> result(
                reinterpret_cast<ModsInstallResult*>(lParam));
            g_mods.installing = false;
            if (result && result->ok) {
                g_mods.progress = 100;
                g_mods.statusError = false;
                g_mods.status = result->message;
                g_mods.fabricInstalled = true;
                g_mods.fabricId = result->fabricId;
                AddFabricProfileEntry(result->fabricId);
                MessageBoxW(hwnd, result->message.c_str(), L"Моды установлены",
                            MB_ICONINFORMATION);
            } else {
                g_mods.statusError = true;
                g_mods.status = result ? result->message : L"Ошибка установки";
                if (result)
                    MessageBoxW(hwnd, result->message.c_str(), L"Не удалось установить мод",
                                MB_ICONERROR);
            }
            UpdateModsButtons();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_MODS_FABRIC_DONE: {
            std::unique_ptr<ModsInstallResult> result(
                reinterpret_cast<ModsInstallResult*>(lParam));
            g_mods.installing = false;
            if (result && result->ok) {
                g_mods.progress = 100;
                g_mods.statusError = false;
                g_mods.status = result->message;
                g_mods.fabricInstalled = true;
                g_mods.fabricId = result->fabricId;
                AddFabricProfileEntry(result->fabricId);
                MessageBoxW(hwnd, result->message.c_str(), L"Fabric установлен",
                            MB_ICONINFORMATION);
            } else {
                g_mods.statusError = true;
                g_mods.status = result ? result->message : L"Ошибка установки Fabric";
                if (result)
                    MessageBoxW(hwnd, result->message.c_str(), L"Не удалось установить Fabric",
                                MB_ICONERROR);
            }
            UpdateModsButtons();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_MODS_PROGRESS:
            g_mods.progress = std::clamp((int)wParam, 0, 100);
            InvalidateRect(hwnd, &g_mods.rcProgress, FALSE);
            InvalidateRect(hwnd, &g_mods.rcStatus, FALSE);
            return 0;
        case WM_APP_MODS_STATUS: {
            std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lParam));
            if (text) {
                g_mods.status = *text;
                g_mods.statusError = false;
            }
            InvalidateRect(hwnd, &g_mods.rcStatus, FALSE);
            return 0;
        }
        case WM_APP_LOG: {
            std::unique_ptr<std::wstring> line(reinterpret_cast<std::wstring*>(lParam));
            if (line) AppendLogLine(*line);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            g_mods.hwnd = nullptr;
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void ShowModsWindow() {
    std::wstring baseVersion = BaseGameVersionForSelected();
    if (baseVersion.empty()) {
        MessageBoxW(g.hwnd, L"Сначала выберите версию игры в списке слева.", L"Моды",
                    MB_ICONINFORMATION);
        return;
    }
    if (!FabricSupportsVersion(baseVersion, VersionTypeById(baseVersion))) {
        MessageBoxW(g.hwnd,
                    L"Моды через Fabric доступны для Minecraft 1.14 и новее.\n\n"
                    L"Для выбранной старой версии можно скачать и запустить игру, "
                    L"а также создать сервер, но не устанавливать Fabric-моды.",
                    L"Моды", MB_ICONINFORMATION);
        return;
    }

    if (g_mods.hwnd) {
        if (baseVersion != g_mods.gameVersion && !g_mods.installing && !g_mods.loading) {
            g_mods.gameDir = g.cfg.gameDir;
            g_mods.gameVersion = baseVersion;
            g_mods.fabricId = FindFabricProfile(g_mods.gameDir, baseVersion);
            g_mods.fabricInstalled = !g_mods.fabricId.empty();
            g_mods.hits.clear();
            g_mods.selected = -1;
            g_mods.progress = 0;
            g_mods.statusError = false;
            g_mods.status = L"Загрузка списка модов...";
            if (g_mods.hList) SendMessageW(g_mods.hList, LB_RESETCONTENT, 0, 0);
            UpdateModsButtons();
            InvalidateRect(g_mods.hwnd, nullptr, FALSE);
            StartModsSearch();
        }
        ShowWindow(g_mods.hwnd, SW_SHOWNORMAL);
        SetForegroundWindow(g_mods.hwnd);
        return;
    }
    g_mods.gameDir = g.cfg.gameDir;
    g_mods.gameVersion = baseVersion;
    g_mods.username = g.cfg.username;
    g_mods.hits.clear();
    g_mods.selected = -1;
    g_mods.progress = 0;
    g_mods.loading = false;
    g_mods.installing = false;
    g_mods.statusError = false;
    g_mods.status = L"Загрузка списка модов...";
    g_mods.fabricId = FindFabricProfile(g_mods.gameDir, baseVersion);
    g_mods.fabricInstalled = !g_mods.fabricId.empty();

    int w = S(900);
    int h = S(640);
    RECT owner{};
    GetWindowRect(g.hwnd, &owner);
    int x = owner.left + ((owner.right - owner.left) - w) / 2;
    int y = owner.top + ((owner.bottom - owner.top) - h) / 2;
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kModsClass, L"GrassLauncher — Моды",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, w, h, g.hwnd,
                                nullptr, g.inst, nullptr);
    if (!hwnd) return;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &dark, sizeof(dark));
    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);
}

// ---------------------------------------------------------------------------
// Server window
// ---------------------------------------------------------------------------

void UpdateServerButtons() {
    if (!g_srv.hwnd) return;
    bool running = g_srv.proc.running;
    if (g_srv.hStart)
        EnableWindow(g_srv.hStart, (!g_srv.starting && !running && !g_srv.stopping) ? TRUE : FALSE);
    if (g_srv.hStop) EnableWindow(g_srv.hStop, (running && !g_srv.stopping) ? TRUE : FALSE);
    if (g_srv.hUpnp) EnableWindow(g_srv.hUpnp, (!g_srv.upnpBusy) ? TRUE : FALSE);
    if (g_srv.hCopy) EnableWindow(g_srv.hCopy, TRUE);
}

void LayoutServerWindow() {
    if (!g_srv.hwnd) return;
    RECT rc{};
    GetClientRect(g_srv.hwnd, &rc);
    int cw = rc.right;
    int ch = rc.bottom;
    int m = S(18);
    g_srv.rcHeader = {m, m, cw - m, m + S(64)};
    g_srv.rcSettings = {m, m + S(76), cw - m, m + S(76) + S(166)};
    g_srv.rcAddress = {m, g_srv.rcSettings.bottom + S(10), cw - m,
                       g_srv.rcSettings.bottom + S(10) + S(88)};
    int buttonsTop = g_srv.rcAddress.bottom + S(10);
    g_srv.rcLogCard = {m, buttonsTop + S(46), cw - m, ch - S(44)};
    g_srv.rcLogEdit = {g_srv.rcLogCard.left + S(10), g_srv.rcLogCard.top + S(30),
                       g_srv.rcLogCard.right - S(10), g_srv.rcLogCard.bottom - S(10)};
    g_srv.rcStatus = {m, ch - S(22), cw - m, ch - S(4)};
    g_srv.rcProgress = {m, ch - S(32), cw - m, ch - S(26)};

    int px = g_srv.rcSettings.left + S(16);
    int innerW = g_srv.rcSettings.right - g_srv.rcSettings.left - S(32);
    int row1 = g_srv.rcSettings.top + S(42);
    int nameW = std::min(S(280), innerW - S(330));
    if (g_srv.hName) MoveWindow(g_srv.hName, px, row1, nameW, S(34), TRUE);
    int portX = px + nameW + S(16);
    if (g_srv.hPort) MoveWindow(g_srv.hPort, portX, row1, S(110), S(34), TRUE);
    int playersX = portX + S(110) + S(16);
    if (g_srv.hPlayers) MoveWindow(g_srv.hPlayers, playersX, row1, S(110), S(34), TRUE);
    int ramX = playersX + S(110) + S(16);
    if (g_srv.hRam) MoveWindow(g_srv.hRam, ramX, row1, S(110), S(34), TRUE);

    int row2 = g_srv.rcSettings.top + S(112);
    if (g_srv.hMotd) MoveWindow(g_srv.hMotd, px, row2, innerW, S(34), TRUE);

    int by = buttonsTop;
    if (g_srv.hStart) MoveWindow(g_srv.hStart, px, by, S(200), S(36), TRUE);
    if (g_srv.hStop) MoveWindow(g_srv.hStop, px + S(210), by, S(120), S(36), TRUE);
    if (g_srv.hOpen) MoveWindow(g_srv.hOpen, px + S(340), by, S(140), S(36), TRUE);
    if (g_srv.hCopy) MoveWindow(g_srv.hCopy, px + S(490), by, S(150), S(36), TRUE);
    if (g_srv.hUpnp) MoveWindow(g_srv.hUpnp, px + S(650), by, S(150), S(36), TRUE);

    if (g_srv.hLog)
        MoveWindow(g_srv.hLog, g_srv.rcLogEdit.left, g_srv.rcLogEdit.top,
                   std::max(10, (int)(g_srv.rcLogEdit.right - g_srv.rcLogEdit.left)),
                   std::max(10, (int)(g_srv.rcLogEdit.bottom - g_srv.rcLogEdit.top)), TRUE);
    InvalidateRect(g_srv.hwnd, nullptr, FALSE);
}

void TailServerLog() {
    if (!g_srv.hwnd || !g_srv.hLog || g_srv.logPath.empty()) return;
    uint64_t size = FileSize(g_srv.logPath);
    if (size == g_srv.lastLogSize) return;
    g_srv.lastLogSize = size;
    std::vector<uint8_t> data;
    if (!ReadFileBytes(g_srv.logPath, data)) return;
    if (data.size() > 512 * 1024) data.erase(data.begin(), data.end() - 512 * 1024);
    std::wstring text = ToWide(std::string(data.begin(), data.end()));
    SetWindowTextW(g_srv.hLog, text.c_str());
    int len = GetWindowTextLengthW(g_srv.hLog);
    SendMessageW(g_srv.hLog, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(g_srv.hLog, EM_SCROLLCARET, 0, 0);
}

void StartServerPrepare() {
    if (!g_srv.hwnd || g_srv.starting || g_srv.stopping) return;
    if (g_srv.proc.running) {
        MessageBoxW(g_srv.hwnd, L"Сервер уже запущен. Сначала остановите его.", L"Сервер",
                    MB_ICONINFORMATION);
        return;
    }

    std::wstring name = Trim(GetEditText(g_srv.hName));
    if (name.empty()) name = L"server";
    int port = 25565;
    int players = 10;
    int ram = 2048;
    wchar_t* end = nullptr;
    std::wstring portText = Trim(GetEditText(g_srv.hPort));
    if (!portText.empty()) port = (int)wcstol(portText.c_str(), &end, 10);
    std::wstring playersText = Trim(GetEditText(g_srv.hPlayers));
    if (!playersText.empty()) players = (int)wcstol(playersText.c_str(), &end, 10);
    std::wstring ramText = Trim(GetEditText(g_srv.hRam));
    if (!ramText.empty()) ram = (int)wcstol(ramText.c_str(), &end, 10);
    if (port < 1 || port > 65535) {
        MessageBoxW(g_srv.hwnd, L"Порт должен быть от 1 до 65535.", L"Сервер", MB_ICONWARNING);
        return;
    }
    if (players < 1 || players > 100) {
        MessageBoxW(g_srv.hwnd, L"Количество игроков должно быть от 1 до 100.", L"Сервер",
                    MB_ICONWARNING);
        return;
    }
    if (ram < 512 || ram > 65536) {
        MessageBoxW(g_srv.hwnd, L"Память должна быть от 512 до 65536 МБ.", L"Сервер",
                    MB_ICONWARNING);
        return;
    }

    ServerConfig cfg;
    cfg.gameRoot = g_srv.gameDir;
    cfg.versionId = g_srv.versionId;
    cfg.versionUrl = g_srv.versionUrl;
    cfg.name = name;
    cfg.port = port;
    cfg.maxPlayers = players;
    cfg.ramMb = ram;
    cfg.motd = Trim(GetEditText(g_srv.hMotd));
    if (cfg.motd.empty()) cfg.motd = L"GrassLauncher Server";
    cfg.onlineMode = false;

    g_srv.starting = true;
    g_srv.progress = 0;
    g_srv.statusError = false;
    g_srv.status = L"Подготовка сервера...";
    UpdateServerButtons();
    InvalidateRect(g_srv.hwnd, nullptr, FALSE);

    HWND target = g_srv.hwnd;
    std::thread([target, cfg]() {
        auto* result = new ServerPrepareResult();
        result->cfg = cfg;
        try {
            ModsRangeProgress progress;
            progress.target = target;
            progress.start = 0;
            progress.end = 100;
            result->prepared = PrepareServer(cfg, progress);
            result->ok = true;
        } catch (const std::exception& e) {
            result->error = ToWide(e.what());
        } catch (...) {
            result->error = L"Неизвестная ошибка подготовки сервера";
        }
        if (!PostMessageW(target, WM_APP_SERVER_PREPARED, 0, (LPARAM)result)) delete result;
    }).detach();
}

void StopServerAsync() {
    if (!g_srv.hwnd || !g_srv.proc.running || g_srv.stopping) return;
    g_srv.stopping = true;
    g_srv.status = L"Останавливаю сервер...";
    g_srv.statusError = false;
    UpdateServerButtons();
    InvalidateRect(g_srv.hwnd, nullptr, FALSE);

    HWND target = g_srv.hwnd;
    ServerProcess copy = g_srv.proc;
    g_srv.proc.running = false;
    std::thread([target, copy]() mutable {
        StopServer(copy);
        if (!PostMessageW(target, WM_APP_SERVER_STOPPED, 0, 0)) {
        }
    }).detach();
}

void CopyServerAddress() {
    std::wstring address;
    if (!g_srv.publicIp.empty())
        address = g_srv.publicIp;
    else if (!g_srv.localIp.empty())
        address = g_srv.localIp;
    if (address.empty()) return;
    int port = 25565;
    std::wstring portText = Trim(GetEditText(g_srv.hPort));
    if (!portText.empty()) {
        wchar_t* end = nullptr;
        long value = wcstol(portText.c_str(), &end, 10);
        if (end && *end == L'\0') port = (int)value;
    }
    address += L":" + std::to_wstring(port);
    if (!OpenClipboard(g_srv.hwnd)) return;
    EmptyClipboard();
    size_t bytes = (address.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        void* ptr = GlobalLock(mem);
        if (ptr) {
            memcpy(ptr, address.c_str(), bytes);
            GlobalUnlock(mem);
            SetClipboardData(CF_UNICODETEXT, mem);
        }
    }
    CloseClipboard();
    g_srv.status = L"Адрес скопирован: " + address;
    InvalidateRect(g_srv.hwnd, &g_srv.rcStatus, FALSE);
}

void PaintServerWindow(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);
    Gdiplus::Graphics gfx(mem);
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gfx.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    Gdiplus::LinearGradientBrush bg(Gdiplus::Point(0, 0), Gdiplus::Point(0, rc.bottom),
                                    Col::BgTop(), Col::BgBottom());
    gfx.FillRectangle(&bg, 0, 0, rc.right, rc.bottom);

    float x = (float)g_srv.rcHeader.left;
    float y = (float)g_srv.rcHeader.top;
    DrawTextLine(gfx, L"Сервер для друга", g.fH1, Col::Text(),
                 Gdiplus::RectF(x, y - 2.0f, 500.0f, 34.0f));
    DrawTextLine(gfx, L"Minecraft " + g_srv.versionId + L" · офлайн-режим · порт и память настраиваются",
                 g.fSmall, Col::Muted(), Gdiplus::RectF(x, y + (float)S(29), 700.0f, 18.0f));

    FillRound(gfx,
              Gdiplus::RectF((float)g_srv.rcSettings.left, (float)g_srv.rcSettings.top,
                             (float)(g_srv.rcSettings.right - g_srv.rcSettings.left),
                             (float)(g_srv.rcSettings.bottom - g_srv.rcSettings.top)),
              (float)S(12), Col::Card(), Col::Border());
    auto label = [&](const std::wstring& text, HWND edit) {
        RECT r{};
        if (edit) GetWindowRect(edit, &r);
        MapWindowPoints(nullptr, hwnd, (POINT*)&r, 2);
        DrawTextLine(gfx, text, g.fTiny, Col::Dim(),
                     Gdiplus::RectF((float)r.left, (float)r.top - (float)S(17), 220.0f, 15.0f));
        DrawInputFrame(gfx, RECT{r.left - 1, r.top - 1, r.right + 1, r.bottom + 1},
                       GetFocus() == edit);
    };
    label(L"Название папки", g_srv.hName);
    label(L"Порт", g_srv.hPort);
    label(L"Игроков", g_srv.hPlayers);
    label(L"Память, МБ", g_srv.hRam);
    label(L"MOTD", g_srv.hMotd);

    FillRound(gfx,
              Gdiplus::RectF((float)g_srv.rcAddress.left, (float)g_srv.rcAddress.top,
                             (float)(g_srv.rcAddress.right - g_srv.rcAddress.left),
                             (float)(g_srv.rcAddress.bottom - g_srv.rcAddress.top)),
              (float)S(12), Col::ChipBg(), Col::Border());
    int port = 25565;
    std::wstring portText = Trim(GetEditText(g_srv.hPort));
    if (!portText.empty()) {
        wchar_t* end = nullptr;
        long value = wcstol(portText.c_str(), &end, 10);
        if (end && *end == L'\0') port = (int)value;
    }
    float ax = (float)g_srv.rcAddress.left + (float)S(14);
    float ay = (float)g_srv.rcAddress.top + (float)S(10);
    DrawTextLine(gfx, L"Локальная сеть: " +
                          (g_srv.localIp.empty() ? L"не определено" : g_srv.localIp) + L":" +
                          std::to_wstring(port),
                 g.fSmall, Col::Text(), Gdiplus::RectF(ax, ay, 420.0f, 20.0f));
    std::wstring publicText = g_srv.publicIp.empty()
                                  ? (g_srv.publicIpTried ? L"не удалось определить"
                                                         : L"определяется...")
                                  : g_srv.publicIp;
    DrawTextLine(gfx, L"Для друга: " + publicText + L":" + std::to_wstring(port),
                 g.fSmall, g_srv.upnpOk ? Col::Accent() : Col::Muted(),
                 Gdiplus::RectF(ax, ay + 24.0f, 420.0f, 20.0f));
    DrawTextLine(gfx, g_srv.upnpMessage.empty()
                          ? L"Нажмите «Открыть порт», чтобы включить UPnP на роутере."
                          : g_srv.upnpMessage,
                 g.fTiny, g_srv.upnpOk ? Col::Accent() : Col::Dim(),
                 Gdiplus::RectF(ax, ay + 48.0f, 620.0f, 18.0f));

    FillRound(gfx,
              Gdiplus::RectF((float)g_srv.rcLogCard.left, (float)g_srv.rcLogCard.top,
                             (float)(g_srv.rcLogCard.right - g_srv.rcLogCard.left),
                             (float)(g_srv.rcLogCard.bottom - g_srv.rcLogCard.top)),
              (float)S(12), Col::Card(), Col::Border());
    DrawTextLine(gfx, L"КОНСОЛЬ СЕРВЕРА", g.fTiny, Col::Dim(),
                 Gdiplus::RectF((float)g_srv.rcLogCard.left + (float)S(12),
                                (float)g_srv.rcLogCard.top + (float)S(7), 260.0f, 16.0f));

    float px = (float)g_srv.rcProgress.left;
    float py = (float)g_srv.rcProgress.top;
    float pw = (float)(g_srv.rcProgress.right - g_srv.rcProgress.left);
    float ph = (float)(g_srv.rcProgress.bottom - g_srv.rcProgress.top);
    FillRound(gfx, Gdiplus::RectF(px, py, pw, ph), ph * 0.5f, Col::Rgb(36, 41, 48));
    int pct = std::clamp(g_srv.progress, 0, 100);
    if (pct > 0)
        FillRound(gfx, Gdiplus::RectF(px, py, std::max(ph, pw * (float)pct / 100.0f), ph),
                  ph * 0.5f, Col::Accent());
    DrawTextLine(gfx, g_srv.status, g.fSmall,
                 g_srv.statusError ? Col::Danger() : Col::Muted(),
                 Gdiplus::RectF((float)g_srv.rcStatus.left, (float)g_srv.rcStatus.top,
                                (float)(g_srv.rcStatus.right - g_srv.rcStatus.left) - 60.0f,
                                (float)(g_srv.rcStatus.bottom - g_srv.rcStatus.top)));
    wchar_t buf[16];
    swprintf_s(buf, L"%d%%", pct);
    DrawTextLine(gfx, buf, g.fSmallBold, pct > 0 ? Col::Accent() : Col::Dim(),
                 Gdiplus::RectF((float)g_srv.rcStatus.right - 56.0f,
                                (float)g_srv.rcStatus.top, 56.0f,
                                (float)(g_srv.rcStatus.bottom - g_srv.rcStatus.top)),
                 Gdiplus::StringAlignmentFar);

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK ServerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_srv.hwnd = hwnd;
            g_srv.hName = CreateEditControl(hwnd, ID_SRV_NAME, 0, L"server");
            g_srv.hPort = CreateEditControl(hwnd, ID_SRV_PORT, ES_NUMBER, L"25565");
            g_srv.hPlayers = CreateEditControl(hwnd, ID_SRV_PLAYERS, ES_NUMBER, L"10");
            g_srv.hRam = CreateEditControl(hwnd, ID_SRV_RAM, ES_NUMBER, L"2048");
            g_srv.hMotd = CreateEditControl(hwnd, ID_SRV_MOTD, 0, L"GrassLauncher Server");
            SendMessageW(g_srv.hName, EM_SETLIMITTEXT, 40, 0);
            SendMessageW(g_srv.hPort, EM_SETLIMITTEXT, 5, 0);
            SendMessageW(g_srv.hPlayers, EM_SETLIMITTEXT, 3, 0);
            SendMessageW(g_srv.hRam, EM_SETLIMITTEXT, 5, 0);
            SendMessageW(g_srv.hMotd, EM_SETLIMITTEXT, 120, 0);
            SetEditText(g_srv.hName, L"my-server");
            SetEditText(g_srv.hPort, L"25565");
            SetEditText(g_srv.hPlayers, L"10");
            SetEditText(g_srv.hRam, L"2048");
            SetEditText(g_srv.hMotd, L"GrassLauncher Server");
            g_srv.hStart =
                CreateButton(hwnd, ID_SRV_START, L"Создать и запустить", BtnKind::Accent, 200, 36);
            g_srv.hStop = CreateButton(hwnd, ID_SRV_STOP, L"Остановить", BtnKind::Secondary, 120, 36);
            g_srv.hOpen = CreateButton(hwnd, ID_SRV_OPEN, L"Папка сервера", BtnKind::Ghost, 140, 36);
            g_srv.hCopy = CreateButton(hwnd, ID_SRV_COPY, L"Копировать адрес", BtnKind::Ghost, 150, 36);
            g_srv.hUpnp = CreateButton(hwnd, ID_SRV_UPNP, L"Открыть порт", BtnKind::Secondary, 150, 36);
            g_srv.hLog = CreateWindowExW(0, L"EDIT", L"",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE |
                                             ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL,
                                         0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_SRV_LOG, g.inst,
                                         nullptr);
            if (g_srv.hLog) {
                SendMessageW(g_srv.hLog, WM_SETFONT, (WPARAM)g.hFontLog, TRUE);
                SendMessageW(g_srv.hLog, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                             MAKELPARAM(S(8), S(8)));
                SetWindowTheme(g_srv.hLog, L"DarkMode_Explorer", nullptr);
            }
            SetButtonBackdrop(g_srv.hStart, Col::Card());
            SetButtonBackdrop(g_srv.hStop, Col::Card());
            SetButtonBackdrop(g_srv.hOpen, Col::Card());
            SetButtonBackdrop(g_srv.hCopy, Col::Card());
            SetButtonBackdrop(g_srv.hUpnp, Col::Card());
            g_srv.localIp = GetLocalIPv4();
            if (!g_srv.proc.running) {
                g_srv.status = L"Сервер не запущен";
                g_srv.progress = 0;
            } else {
                g_srv.status = L"Сервер запущен";
                g_srv.logPath = g_srv.proc.logPath;
                g_srv.lastLogSize = 0;
            }
            UpdateServerButtons();
            LayoutServerWindow();
            SetTimer(hwnd, 1, 1000, nullptr);
            return 0;
        }
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) LayoutServerWindow();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)lParam;
            if (mmi) {
                mmi->ptMinTrackSize.x = S(780);
                mmi->ptMinTrackSize.y = S(600);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintServerWindow(hwnd);
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(231, 235, 241));
            SetBkColor(hdc, RGB(16, 18, 22));
            return (LRESULT)g.brInput;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(178, 188, 202));
            SetBkColor(hdc, RGB(14, 17, 21));
            return (LRESULT)g.brLog;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            switch (id) {
                case ID_SRV_START:
                    if (code == BN_CLICKED) StartServerPrepare();
                    break;
                case ID_SRV_STOP:
                    if (code == BN_CLICKED) StopServerAsync();
                    break;
                case ID_SRV_OPEN:
                    if (code == BN_CLICKED) {
                        std::wstring dir = g_srv.serverDir.empty()
                                               ? JoinPath(g_srv.gameDir, L"servers")
                                               : g_srv.serverDir;
                        EnsureDir(dir);
                        ShellExecuteW(hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }
                    break;
                case ID_SRV_COPY:
                    if (code == BN_CLICKED) CopyServerAddress();
                    break;
                case ID_SRV_UPNP:
                    if (code == BN_CLICKED) {
                        if (g_srv.upnpBusy) break;
                        g_srv.upnpBusy = true;
                        g_srv.status = L"Открываю порт через UPnP...";
                        UpdateServerButtons();
                        InvalidateRect(hwnd, nullptr, FALSE);
                        HWND target = hwnd;
                        int port = 25565;
                        std::wstring portText = Trim(GetEditText(g_srv.hPort));
                        if (!portText.empty()) {
                            wchar_t* end = nullptr;
                            long value = wcstol(portText.c_str(), &end, 10);
                            if (end && *end == L'\0') port = (int)value;
                        }
                        std::thread([target, port]() {
                            auto* result = new ServerUpnpResult();
                            result->ok = TryOpenUpnpPort(port, result->message);
                            if (!PostMessageW(target, WM_APP_SERVER_UPNP, 0, (LPARAM)result))
                                delete result;
                        }).detach();
                    }
                    break;
                default:
                    break;
            }
            return 0;
        }
        case WM_TIMER:
            if (wParam == 1) {
                if (g_srv.proc.running && !g_srv.stopping) {
                    if (!IsServerRunning(g_srv.proc)) {
                        StopServer(g_srv.proc);
                        g_srv.proc = ServerProcess{};
                        g_srv.status = L"Сервер остановлен";
                        g_srv.statusError = false;
                        g_srv.progress = 100;
                        UpdateServerButtons();
                        InvalidateRect(hwnd, nullptr, FALSE);
                    } else {
                        TailServerLog();
                    }
                }
                if (!g_srv.publicIpBusy && !g_srv.publicIpTried && g_srv.publicIp.empty()) {
                    g_srv.publicIpBusy = true;
                    g_srv.publicIpTried = true;
                    HWND target = hwnd;
                    std::thread([target]() {
                        std::wstring ip = GetPublicIPv4();
                        auto* text = new std::wstring(ip);
                        if (!PostMessageW(target, WM_APP_SERVER_IP, 0, (LPARAM)text)) delete text;
                    }).detach();
                }
            }
            return 0;
        case WM_APP_SERVER_PREPARED: {
            std::unique_ptr<ServerPrepareResult> result(
                reinterpret_cast<ServerPrepareResult*>(lParam));
            g_srv.starting = false;
            if (!result || !result->ok) {
                g_srv.statusError = true;
                g_srv.status = result ? result->error : L"Ошибка подготовки сервера";
                if (result)
                    MessageBoxW(hwnd, result->error.c_str(), L"Не удалось создать сервер",
                                MB_ICONERROR);
                UpdateServerButtons();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            try {
                ModsRangeProgress progress;
                progress.target = hwnd;
                g_srv.proc = StartServer(result->prepared, result->cfg, progress);
                g_srv.serverDir = result->prepared.serverDir;
                g_srv.logPath = g_srv.proc.logPath;
                g_srv.lastLogSize = 0;
                g_srv.status = L"Сервер запущен";
                g_srv.statusError = false;
                g_srv.progress = 100;
                SetTimer(hwnd, 1, 1000, nullptr);
                InvalidateRect(hwnd, nullptr, FALSE);
            } catch (const std::exception& e) {
                g_srv.statusError = true;
                g_srv.status = ToWide(e.what());
                MessageBoxW(hwnd, g_srv.status.c_str(), L"Не удалось запустить сервер",
                            MB_ICONERROR);
            }
            UpdateServerButtons();
            return 0;
        }
        case WM_APP_SERVER_STOPPED:
            g_srv.stopping = false;
            g_srv.proc = ServerProcess{};
            g_srv.status = L"Сервер остановлен";
            g_srv.statusError = false;
            g_srv.progress = 100;
            UpdateServerButtons();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_APP_SERVER_IP: {
            std::unique_ptr<std::wstring> ip(reinterpret_cast<std::wstring*>(lParam));
            g_srv.publicIpBusy = false;
            if (ip && !ip->empty()) g_srv.publicIp = *ip;
            InvalidateRect(hwnd, &g_srv.rcAddress, FALSE);
            return 0;
        }
        case WM_APP_SERVER_UPNP: {
            std::unique_ptr<ServerUpnpResult> result(
                reinterpret_cast<ServerUpnpResult*>(lParam));
            g_srv.upnpBusy = false;
            if (result) {
                g_srv.upnpOk = result->ok;
                g_srv.upnpMessage = result->message;
                g_srv.status = result->message;
                g_srv.statusError = !result->ok;
            }
            UpdateServerButtons();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_MODS_PROGRESS:
            g_srv.progress = std::clamp((int)wParam, 0, 100);
            InvalidateRect(hwnd, &g_srv.rcProgress, FALSE);
            InvalidateRect(hwnd, &g_srv.rcStatus, FALSE);
            return 0;
        case WM_APP_MODS_STATUS: {
            std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lParam));
            if (text) {
                g_srv.status = *text;
                g_srv.statusError = false;
            }
            InvalidateRect(hwnd, &g_srv.rcStatus, FALSE);
            return 0;
        }
        case WM_APP_LOG: {
            std::unique_ptr<std::wstring> line(reinterpret_cast<std::wstring*>(lParam));
            if (line) AppendLogLine(*line);
            return 0;
        }
        case WM_CLOSE:
            KillTimer(hwnd, 1);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, 1);
            g_srv.hwnd = nullptr;
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void ShowServerWindow() {
    if (g_srv.hwnd) {
        if (!g_srv.proc.running && !g_srv.starting && !g_srv.stopping) {
            std::wstring base = BaseGameVersionForSelected();
            if (!base.empty()) {
                g_srv.gameDir = g.cfg.gameDir;
                g_srv.versionId = base;
                g_srv.versionUrl.clear();
                for (const auto& version : g.versions) {
                    if (version.id == base) {
                        g_srv.versionUrl = version.url;
                        break;
                    }
                }
                g_srv.status = L"Сервер не запущен";
                g_srv.statusError = false;
                g_srv.progress = 0;
                InvalidateRect(g_srv.hwnd, nullptr, FALSE);
            }
        }
        ShowWindow(g_srv.hwnd, SW_SHOWNORMAL);
        SetForegroundWindow(g_srv.hwnd);
        return;
    }
    std::wstring baseVersion = BaseGameVersionForSelected();
    if (baseVersion.empty()) {
        MessageBoxW(g.hwnd, L"Сначала выберите версию игры в списке слева.", L"Сервер",
                    MB_ICONINFORMATION);
        return;
    }
    g_srv.gameDir = g.cfg.gameDir;
    g_srv.versionId = baseVersion;
    g_srv.versionUrl.clear();
    for (const auto& version : g.versions) {
        if (version.id == baseVersion) {
            g_srv.versionUrl = version.url;
            break;
        }
    }
    g_srv.username = g.cfg.username;
    g_srv.statusError = false;
    g_srv.starting = false;
    g_srv.stopping = false;
    g_srv.upnpBusy = false;
    g_srv.upnpMessage.clear();
    g_srv.upnpOk = false;
    g_srv.publicIp.clear();
    g_srv.publicIpBusy = false;
    g_srv.publicIpTried = false;
    g_srv.localIp = GetLocalIPv4();

    int w = S(860);
    int h = S(680);
    RECT owner{};
    GetWindowRect(g.hwnd, &owner);
    int x = owner.left + ((owner.right - owner.left) - w) / 2;
    int y = owner.top + ((owner.bottom - owner.top) - h) / 2;
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kServerClass, L"GrassLauncher — Сервер",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, w, h, g.hwnd,
                                nullptr, g.inst, nullptr);
    if (!hwnd) return;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &dark, sizeof(dark));
    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);
}

// ---------------------------------------------------------------------------
// Main window
// ---------------------------------------------------------------------------

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g.hwnd = hwnd;
            UINT dpi = GetDpiForWindow(hwnd);
            g.dpi = dpi ? (int)dpi : 96;
            CreateFonts();
            CreateBrushes();
            CreateControls(hwnd);
            LayoutControls();
            SetWindowTheme(g.hLog, L"DarkMode_Explorer", nullptr);
            SetWindowTheme(g.hList, L"DarkMode_Explorer", nullptr);
            AppendLogLine(L"GrassLauncher 1.0 — неофициальный лаунчер Minecraft");
            AppendLogLine(L"Игровая папка: " + g.cfg.gameDir);
            if (g.cfg.javaPath.empty())
                AppendLogLine(L"Java будет найдена автоматически или скачана при первом запуске");
            StartManifestLoad();
            return 0;
        }
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) LayoutControls();
            return 0;
        case WM_DPICHANGED: {
            int oldDpi = g.dpi > 0 ? g.dpi : 96;
            int newDpi = HIWORD(wParam) ? (int)HIWORD(wParam) : (int)LOWORD(wParam);
            if (newDpi <= 0) newDpi = oldDpi;
            g.dpi = newDpi;
            DeleteFonts();
            CreateFonts();
            CreateBrushes();
            ApplyControlFonts();
            RECT wr{};
            GetWindowRect(hwnd, &wr);
            int w = MulDiv(wr.right - wr.left, newDpi, oldDpi);
            int h = MulDiv(wr.bottom - wr.top, newDpi, oldDpi);
            FitWindowToMonitor(hwnd, w, h);
            LayoutControls();
            return 0;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mmi = (MINMAXINFO*)lParam;
            if (mmi) {
                mmi->ptMinTrackSize.x = S(960);
                mmi->ptMinTrackSize.y = S(640);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintMain(hwnd);
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(231, 235, 241));
            SetBkColor(hdc, RGB(16, 18, 22));
            return (LRESULT)g.brInput;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(178, 188, 202));
            SetBkColor(hdc, RGB(14, 17, 21));
            return (LRESULT)g.brLog;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            HWND ctl = (HWND)lParam;
            if (ctl && (code == EN_SETFOCUS || code == EN_KILLFOCUS)) {
                g.focusedEdit = code == EN_SETFOCUS ? ctl : (g.focusedEdit == ctl ? nullptr : g.focusedEdit);
                InvalidateRect(hwnd, &g.rcSettingsCard, FALSE);
                return 0;
            }
            switch (id) {
                case ID_SEARCH:
                    if (code == EN_CHANGE) {
                        g.search = GetEditText(g.hSearch);
                        auto list = FilteredIndices();
                        bool visible = false;
                        for (int i : list)
                            if (g.versions[(size_t)i].id == g.selectedId) visible = true;
                        if (!visible) {
                            g.selectedId = list.empty() ? L"" : g.versions[(size_t)list.front()].id;
                            g.cfg.lastVersion = g.selectedId;
                            UpdatePlayButton();
                            InvalidateRect(hwnd, &g.rcHeader, FALSE);
                        }
                        InvalidateRect(g.hList, nullptr, FALSE);
                    }
                    break;
                case ID_USERNAME:
                    if (code == EN_CHANGE) g.cfg.username = GetEditText(g.hUser);
                    break;
                case ID_RAM:
                    if (code == EN_CHANGE) {
                        std::wstring text = Trim(GetEditText(g.hRam));
                        if (!text.empty()) {
                            wchar_t* end = nullptr;
                            long v = wcstol(text.c_str(), &end, 10);
                            if (end && *end == L'\0' && v > 0) g.cfg.ramMb = (int)v;
                        }
                    }
                    break;
                case ID_JAVAPATH:
                    if (code == EN_CHANGE) g.cfg.javaPath = GetEditText(g.hJava);
                    break;
                case ID_GAMEDIR:
                    if (code == EN_CHANGE) g.cfg.gameDir = GetEditText(g.hGameDir);
                    break;
                case ID_SNAPSHOTS:
                    if (code == BN_CLICKED) ToggleSnapshots();
                    break;
                case ID_REFRESH:
                    if (code == BN_CLICKED) StartManifestLoad();
                    break;
                case ID_PLAY:
                    if (code == BN_CLICKED) StartInstall();
                    break;
                case ID_BROWSE_JAVA:
                    if (code == BN_CLICKED) BrowseJava();
                    break;
                case ID_BROWSE_DIR:
                    if (code == BN_CLICKED) BrowseGameDir();
                    break;
                case ID_OPEN_FOLDER:
                    if (code == BN_CLICKED) OpenGameFolder();
                    break;
                case ID_MODS:
                    if (code == BN_CLICKED) ShowModsWindow();
                    break;
                case ID_SERVER:
                    if (code == BN_CLICKED) ShowServerWindow();
                    break;
                case ID_CLEAR_LOG:
                    if (code == BN_CLICKED) {
                        g.logLines.clear();
                        if (g.hLog) SetWindowTextW(g.hLog, L"");
                    }
                    break;
                default:
                    break;
            }
            return 0;
        }
        case WM_APP_MANIFEST: {
            std::unique_ptr<ManifestResult> res(reinterpret_cast<ManifestResult*>(lParam));
            g.manifestLoading = false;
            if (g.hRefresh) EnableWindow(g.hRefresh, TRUE);
            if (res) {
                if (!res->error.empty()) {
                    g.statusError = true;
                    g.status = L"Не удалось загрузить список версий";
                    AppendLogLine(L"Ошибка: " + res->error);
                    MessageBoxW(hwnd, res->error.c_str(), L"Ошибка загрузки списка версий",
                                MB_ICONERROR);
                } else {
                    g.versions = std::move(res->versions);
                    DiscoverLoaderProfiles();
                    RefreshInstalled();
                    g.statusError = false;
                    bool keep = false;
                    for (const auto& v : g.versions)
                        if (v.id == g.selectedId) keep = true;
                    if (!keep) {
                        g.selectedId.clear();
                        for (const auto& v : g.versions) {
                            if (v.id == g.cfg.lastVersion) {
                                if (v.type != L"snapshot" || g.cfg.showSnapshots) {
                                    g.selectedId = v.id;
                                    keep = true;
                                }
                                break;
                            }
                        }
                        if (!keep) {
                            for (const auto& v : g.versions) {
                                if (v.type == L"release") {
                                    g.selectedId = v.id;
                                    break;
                                }
                            }
                        }
                        if (g.selectedId.empty() && !g.versions.empty())
                            g.selectedId = g.versions.front().id;
                    }
                    g.cfg.lastVersion = g.selectedId;
                    g.status = L"Выберите версию и нажмите «Играть»";
                    UpdatePlayButton();
                    InvalidateRect(g.hList, nullptr, FALSE);
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_LOG: {
            std::unique_ptr<std::wstring> line(reinterpret_cast<std::wstring*>(lParam));
            if (line) AppendLogLine(*line);
            return 0;
        }
        case WM_APP_STATUS: {
            std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lParam));
            if (text) {
                g.status = *text;
                g.statusError = false;
            }
            InvalidateRect(hwnd, &g.rcStatus, FALSE);
            InvalidateRect(hwnd, &g.rcProgress, FALSE);
            return 0;
        }
        case WM_APP_PROGRESS:
            g.progress = std::clamp((int)wParam, 0, 100);
            InvalidateRect(hwnd, &g.rcProgress, FALSE);
            InvalidateRect(hwnd, &g.rcStatus, FALSE);
            return 0;
        case WM_APP_TASK_DONE: {
            std::unique_ptr<std::wstring> error(reinterpret_cast<std::wstring*>(lParam));
            g.busy = false;
            UpdatePlayButton();
            if (g.hRefresh) EnableWindow(g.hRefresh, TRUE);
            RefreshInstalled();
            if (error && !error->empty()) {
                g.statusError = true;
                g.status = L"Ошибка запуска";
                AppendLogLine(L"ОШИБКА: " + *error);
                InvalidateRect(hwnd, nullptr, FALSE);
                MessageBoxW(hwnd, error->c_str(), L"Не удалось запустить игру", MB_ICONERROR);
            } else {
                g.statusError = false;
                g.status = L"Игра запущена";
                g.progress = 100;
                AppendLogLine(L"Игра запущена. Хорошей игры!");
                SaveConfig();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_CLOSE: {
            if (g.busy) {
                int answer = MessageBoxW(hwnd,
                                         L"Идёт установка или запуск игры. Выйти из лаунчера?",
                                         L"GrassLauncher", MB_ICONQUESTION | MB_YESNO);
                if (answer != IDYES) return 0;
            }
            if (g_srv.proc.running || g_srv.stopping) {
                int answer = MessageBoxW(
                    hwnd,
                    L"Сервер Minecraft ещё работает. Остановить его перед выходом?\n\n"
                    L"«Нет» — оставить сервер запущенным, «Отмена» — вернуться в лаунчер.",
                    L"Сервер запущен", MB_ICONQUESTION | MB_YESNOCANCEL);
                if (answer == IDCANCEL) return 0;
                if (answer == IDYES) StopServer(g_srv.proc);
            }
            SaveConfig();
            DestroyWindow(hwnd);
            return 0;
        }
        case WM_DESTROY:
            DeleteFonts();
            if (g.brInput) {
                DeleteObject(g.brInput);
                g.brInput = nullptr;
            }
            if (g.brLog) {
                DeleteObject(g.brLog);
                g.brLog = nullptr;
            }
            if (g.brList) {
                DeleteObject(g.brList);
                g.brList = nullptr;
            }
            if (g.iconBig) {
                DestroyIcon(g.iconBig);
                g.iconBig = nullptr;
            }
            if (g.iconSmall) {
                DestroyIcon(g.iconSmall);
                g.iconSmall = nullptr;
            }
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Gdiplus::GdiplusStartupInput gdiplusInput;
    if (Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusInput, nullptr) != Gdiplus::Ok) return 1;

    g.inst = instance;
    LoadConfig();

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    g.iconBig = CreateAppIcon(GetSystemMetrics(SM_CXICON));
    g.iconSmall = CreateAppIcon(GetSystemMetrics(SM_CXSMICON));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = g.iconBig;
    wc.hIconSm = g.iconSmall;
    wc.lpszClassName = kMainClass;
    if (!RegisterClassExW(&wc)) return 1;

    WNDCLASSEXW lc{};
    lc.cbSize = sizeof(lc);
    lc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    lc.lpfnWndProc = ListProc;
    lc.hInstance = instance;
    lc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    lc.lpszClassName = kListClass;
    if (!RegisterClassExW(&lc)) return 1;

    WNDCLASSEXW bc{};
    bc.cbSize = sizeof(bc);
    bc.style = CS_HREDRAW | CS_VREDRAW;
    bc.lpfnWndProc = ButtonProc;
    bc.hInstance = instance;
    bc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    bc.lpszClassName = kButtonClass;
    if (!RegisterClassExW(&bc)) return 1;

    WNDCLASSEXW mc{};
    mc.cbSize = sizeof(mc);
    mc.style = CS_HREDRAW | CS_VREDRAW;
    mc.lpfnWndProc = ModsWndProc;
    mc.hInstance = instance;
    mc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    mc.lpszClassName = kModsClass;
    if (!RegisterClassExW(&mc)) return 1;

    WNDCLASSEXW sc{};
    sc.cbSize = sizeof(sc);
    sc.style = CS_HREDRAW | CS_VREDRAW;
    sc.lpfnWndProc = ServerWndProc;
    sc.hInstance = instance;
    sc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    sc.lpszClassName = kServerClass;
    if (!RegisterClassExW(&sc)) return 1;

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int startDpi = SystemDpiValue();
    int w = MulDiv(g.cfg.windowW, startDpi, 96);
    int h = MulDiv(g.cfg.windowH, startDpi, 96);
    w = std::min(w, (int)(work.right - work.left));
    h = std::min(h, (int)(work.bottom - work.top));
    int x = work.left + ((work.right - work.left) - w) / 2;
    int y = work.top + ((work.bottom - work.top) - h) / 2;

    HWND hwnd = CreateWindowExW(0, kMainClass, kAppTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                x, y, w, h, nullptr, nullptr, instance, nullptr);
    if (!hwnd) return 1;

    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    COLORREF caption = RGB(18, 21, 26);
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    COLORREF captionText = RGB(231, 235, 241);
    DwmSetWindowAttribute(hwnd, DWMWA_TEXT_COLOR, &captionText, sizeof(captionText));

    ShowWindow(hwnd, nCmdShow ? nCmdShow : SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB) {
            bool back = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            HWND next = GetNextDlgTabItem(g.hwnd, GetFocus(), back ? TRUE : FALSE);
            if (next) SetFocus(next);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == L'A' &&
            (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            wchar_t cls[16]{};
            GetClassNameW(msg.hwnd, cls, 16);
            if (_wcsicmp(cls, L"Edit") == 0) {
                SendMessageW(msg.hwnd, EM_SETSEL, 0, -1);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Gdiplus::GdiplusShutdown(g_gdiplusToken);
    CoUninitialize();
    return (int)msg.wParam;
}
