// Noirstrap - a black & white Roblox bootstrapper with multi-instance, FPS unlock,
// performance tweaks, screen filters and a hardware overlay.
#include "App.h"
#include "UI.h"
#include "Config.h"
#include "Launcher.h"
#include "Installer.h"
#include "SysMonitor.h"
#include "Overlay.h"
#include "Filters.h"
#include "ClipEdit.h"
#include "Discord.h"
#include "Media.h"
#include "BrowserLink.h"
#include "MiniPlayer.h"
#include "Hotkeys.h"
#include "MultiInstance.h"
#include "Protocol.h"
#include "Setup.h"
#include "Lang.h"
#include "Games.h"
#include "Card.h"
#include "Crosshair.h"
#include "Speedrun.h"
#include "SelfUpdate.h"
#include "Replay.h"
#include "Mods.h"
#include "Util.h"
#include "AntiAfk.h"
#include "Theme.h"
#include "Backup.h"
#include "Http.h"

#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include <thread>
#include <mutex>
#include <atomic>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static std::wstring g_wndClass = L"NoirstrapWnd";
static const UINT WM_TRAY = WM_APP + 1;
static const ULONG_PTR COPY_LAUNCH = 1, COPY_SHOW = 2;

namespace app {
HWND g_hwnd = nullptr;
float g_dpi = 1.f;
bool g_multiConflict = false;
}

static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static IDXGISwapChain* g_swap = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;

enum class Mode { Start, Splash, Full, Panel, Music, Setup, WhatsNew, Update, Afk };
static Mode g_mode = Mode::Full;
static Mode g_prevMode = Mode::Full;     // what to go back to when the panel closes
static bool g_prevVisible = false;
static bool g_prevIconic = false;        // the settings window was minimized when the panel opened
static HWND g_panelReturn = nullptr;     // Roblox window to refocus after the panel
static uint64_t g_panelOpenedAt = 0;
static bool g_startLaunching = false;    // start menu "Launch Roblox" was clicked
static bool g_userOpened = false;        // the full settings UI was shown at least once
static bool g_launchSession = false;     // browser launch or start-menu launch: may auto-exit
static bool g_quit = false;
static uint64_t g_splashSince = 0;
static uint64_t g_readyAt = 0;           // launch screens: when Roblox's window showed up
static int g_launchBaseWindows = 0;      // Roblox windows that were already open when the launch began
static bool g_mediaOn = false, g_linkOn = false;
static Mode g_newsReturn = Mode::Start;    // where "What's new" goes back to
static NOTIFYICONDATAW g_nid{};

// ------------------------------------------------------------------ D3D
static void CreateRT() {
    ID3D11Texture2D* bb = nullptr;
    g_swap->GetBuffer(0, IID_PPV_ARGS(&bb));
    if (bb) { g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv); bb->Release(); }
}
static void CleanupRT() { if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; } }

static bool CreateDevice(HWND h) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = h;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    D3D_FEATURE_LEVEL fl;
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    // video support: the clip editor plays clips through this device
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                               levels, 2, D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, &fl, &g_ctx);
    if (FAILED(hr))
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                           &sd, &g_swap, &g_dev, &fl, &g_ctx);
    if (hr == DXGI_ERROR_UNSUPPORTED)
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                           &sd, &g_swap, &g_dev, &fl, &g_ctx);
    if (FAILED(hr)) return false;
    CreateRT();
    return true;
}


// Test hook (--ui-shot): save the current backbuffer as a 24-bit BMP, without ever showing the window.
static bool g_noShow = false;
static void SaveBackbuffer(const std::wstring& path) {
    ID3D11Texture2D* bb = nullptr;
    g_swap->GetBuffer(0, IID_PPV_ARGS(&bb));
    if (!bb) return;
    D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
    ID3D11Texture2D* st = nullptr;
    if (SUCCEEDED(g_dev->CreateTexture2D(&d, nullptr, &st))) {
        g_ctx->CopyResource(st, bb);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g_ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
            int W = (int)d.Width, H = (int)d.Height, rowB = (W * 3 + 3) & ~3;
            std::string img((size_t)rowB * H, '\0');
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const uint8_t* p = (const uint8_t*)m.pData + (size_t)y * m.RowPitch + x * 4;   // RGBA
                    uint8_t* o = (uint8_t*)&img[(size_t)(H - 1 - y) * rowB + x * 3];
                    o[0] = p[2]; o[1] = p[1]; o[2] = p[0];
                }
            g_ctx->Unmap(st, 0);
            BITMAPFILEHEADER fh{ 0x4D42, (DWORD)(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + img.size()), 0, 0,
                                 sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) };
            BITMAPINFOHEADER ih{ sizeof ih, W, H, 1, 24, BI_RGB };
            std::string f((const char*)&fh, sizeof fh);
            f.append((const char*)&ih, sizeof ih);
            util::WriteFileBytes(path, f + img);
        }
        st->Release();
    }
    bb->Release();
}
static void CleanupDevice() {
    CleanupRT();
    if (g_swap) g_swap->Release();
    if (g_ctx) g_ctx->Release();
    if (g_dev) g_dev->Release();
}

// ------------------------------------------------------------------ window modes
static SIZE BaseSize(Mode m) {
    switch (m) {
        case Mode::Start:  return { 600, 290 };
        case Mode::Setup:  return { 660, 600 };
        case Mode::WhatsNew: return { 660, 600 };
        case Mode::Update: return { 600, 380 };
        case Mode::Splash: return { 480, 190 };
        case Mode::Panel:  return { 440, 680 };
        case Mode::Afk:    return { 420, 980 };
        case Mode::Music:  return { 760, config::Get().music && config::Get().musicLink ? 720 : 468 };
        default:           return { 1180, 800 };
    }
}

static RECT CenteredRect(Mode m) {
    SIZE b = BaseSize(m);
    int w = (int)(b.cx * app::g_dpi), h = (int)(b.cy * app::g_dpi);
    MONITORINFO mi{ sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(app::g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    RECT wa = mi.rcWork;
    w = std::min<int>(w, wa.right - wa.left); h = std::min<int>(h, wa.bottom - wa.top);
    int x = wa.left + (wa.right - wa.left - w) / 2, y = wa.top + (wa.bottom - wa.top - h) / 2;
    return { x, y, x + w, y + h };
}

static void PlaceCentered() {
    // Restore a minimized window first: resizing it while minimized only changes the minimized
    // placement, and the restore afterwards would bring back the old (e.g. settings) size.
    if (IsIconic(app::g_hwnd)) ShowWindow(app::g_hwnd, SW_SHOWNOACTIVATE);
    RECT r = CenteredRect(g_mode);
    SetWindowPos(app::g_hwnd, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE);
}

// ------------------------------------------------------------------ mode transitions
// Switching screens while the window is up (start menu -> settings, setup -> start menu, What's new...)
// doesn't jump: the old screen fades under a cover, the window glides to its new size and place with
// the icon in the middle, then the new screen's own entrance plays as the cover lifts.
struct Morph { bool on = false, switched = false; Mode to = Mode::Full; RECT a{}, b{}; uint64_t t0 = 0; };
static Morph g_morph;
static const float kMorphOut = 0.14f, kMorphMove = 0.36f, kMorphIn = 0.34f;

static bool Morphable(Mode m) { return m != Mode::Panel && m != Mode::Music && m != Mode::Afk; }

static void FinishMorph() {
    if (!g_morph.on) return;
    g_morph.on = false;
    g_mode = g_morph.to;
    PlaceCentered();
    ui::ResetAnim();
    ui::SetCover(0);
}

static float MorphEase(float t) { t = std::clamp(t, 0.f, 1.f); return t < 0.5f ? 4 * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) * 0.5f; }

// Called every frame from the main loop.
static void StepMorph() {
    if (!g_morph.on) { ui::SetCover(0); return; }
    float t = (GetTickCount64() - g_morph.t0) / 1000.f;
    if (t < kMorphOut) { ui::SetCover(MorphEase(t / kMorphOut)); return; }
    if (t < kMorphOut + kMorphMove) {
        ui::SetCover(1);
        float k = MorphEase((t - kMorphOut) / kMorphMove);
        auto L = [&](LONG a, LONG b) { return (int)std::lround(a + (b - a) * k); };
        RECT& a = g_morph.a; RECT& b = g_morph.b;
        int x = L(a.left, b.left), y = L(a.top, b.top), r = L(a.right, b.right), btm = L(a.bottom, b.bottom);
        SetWindowPos(app::g_hwnd, nullptr, x, y, r - x, btm - y, SWP_NOZORDER | SWP_NOACTIVATE);
        return;
    }
    if (!g_morph.switched) {   // arrived: the new screen starts its entrance under the lifting cover
        g_morph.switched = true;
        g_mode = g_morph.to;
        RECT& b = g_morph.b;
        SetWindowPos(app::g_hwnd, nullptr, b.left, b.top, b.right - b.left, b.bottom - b.top, SWP_NOZORDER | SWP_NOACTIVATE);
        ui::ResetAnim();
    }
    float k = (t - kMorphOut - kMorphMove) / kMorphIn;
    ui::SetCover(1.f - MorphEase(k));
    if (k >= 1.f) { g_morph.on = false; ui::SetCover(0); }
}

// Bring a window to the front. Windows allows it because we just received the input that asked
// for it (hotkey, tray or button click), or the launching process called AllowSetForegroundWindow.
static void ForceForeground(HWND h) {
    ShowWindow(h, SW_SHOW);
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    BringWindowToTop(h);
    SetForegroundWindow(h);
    SetFocus(h);
}

static void SetMode(Mode m, bool show = true) {
    FinishMorph();   // a new switch mid-transition: land the old one first
    if (m == Mode::Full) g_userOpened = true;
    bool animate = show && !g_noShow && m != g_mode && Morphable(m) && Morphable(g_mode) &&
                   IsWindowVisible(app::g_hwnd) && !IsIconic(app::g_hwnd);
    if (animate) {
        GetWindowRect(app::g_hwnd, &g_morph.a);
        g_morph.b = CenteredRect(m);
        g_morph.to = m;
        g_morph.switched = false;
        g_morph.t0 = GetTickCount64();
        g_morph.on = true;
        ForceForeground(app::g_hwnd);
        return;
    }
    g_mode = m;
    PlaceCentered();
    ui::ResetAnim();
    if (show && !g_noShow) ForceForeground(app::g_hwnd);
}

static void ShowMain() { SetMode(Mode::Full); }

// Roblox clients that have a visible window right now.
static int RobloxWindows() {
    int n = 0;
    for (auto& r : sysmon::Get().roblox) if (r.hwnd && IsWindowVisible(r.hwnd)) ++n;
    return n;
}
static void MarkLaunchStart() { g_launchBaseWindows = RobloxWindows(); g_readyAt = 0; }

static void ShowSplash() {
    g_splashSince = GetTickCount64();
    MarkLaunchStart();
    SetMode(Mode::Splash);
}

static bool IsPanel() { return g_mode == Mode::Panel || g_mode == Mode::Music || g_mode == Mode::Afk; }

// The part of the Roblox window that's on its monitor (panels are placed inside it).
static RECT PanelArea(HWND roblox) {
    RECT r{}, out{};
    MONITORINFO mi{ sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(roblox, MONITOR_DEFAULTTONEAREST), &mi);
    if (!roblox || !GetWindowRect(roblox, &r) || !IntersectRect(&out, &r, &mi.rcMonitor)) out = mi.rcWork;
    return out;
}

static void PanelPos(Mode kind, float*& fx, float*& fy) {
    Config& c = config::Get();
    if (kind == Mode::Music) { fx = &c.musicFx; fy = &c.musicFy; }
    else { fx = &c.filterFx; fy = &c.filterFy; }
}

// Panel dragged by its header: remember where, relative to the game window, so it
// comes back to the same spot even if the Roblox window moves or resizes.
static void SavePanelPos() {
    if (!IsPanel()) return;
    RECT a = PanelArea(g_panelReturn && IsWindow(g_panelReturn) ? g_panelReturn : nullptr), w;
    GetWindowRect(app::g_hwnd, &w);
    int fw = (a.right - a.left) - (w.right - w.left), fh = (a.bottom - a.top) - (w.bottom - w.top);
    std::lock_guard lk(config::Mutex());
    float *fx, *fy; PanelPos(g_mode, fx, fy);
    *fx = fw > 0 ? std::clamp((float)(w.left - a.left) / fw, 0.f, 1.f) : 0.5f;
    *fy = fh > 0 ? std::clamp((float)(w.top - a.top) / fh, 0.f, 1.f) : 0.5f;
}

static void PlacePanel(HWND roblox, Mode kind) {
    SIZE b = BaseSize(kind);
    int w = (int)(b.cx * app::g_dpi), h = (int)(b.cy * app::g_dpi);
    RECT a = PanelArea(roblox);
    MONITORINFO mi{ sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(roblox, MONITOR_DEFAULTTONEAREST), &mi);
    h = std::min<int>(h, mi.rcWork.bottom - mi.rcWork.top - 40);
    w = std::min<int>(w, mi.rcWork.right - mi.rcWork.left - 20);
    float fx, fy;
    { std::lock_guard lk(config::Mutex()); float *px, *py; PanelPos(kind, px, py); fx = *px; fy = *py; }
    int x, y, m = (int)(28 * app::g_dpi);
    if (fx >= 0 && fy >= 0) {
        x = a.left + (int)(fx * ((a.right - a.left) - w));
        y = a.top + (int)(fy * ((a.bottom - a.top) - h));
    } else if (kind == Mode::Music) {          // default: centred, low (above the hotbar)
        x = a.left + ((a.right - a.left) - w) / 2;
        y = a.bottom - h - (int)(110 * app::g_dpi);
    } else {                                    // default: right edge, centred vertically
        x = a.right - w - m;
        y = a.top + ((a.bottom - a.top) - h) / 2;
    }
    x = std::clamp<int>(x, mi.rcMonitor.left, std::max<int>(mi.rcMonitor.left, mi.rcMonitor.right - w));
    y = std::clamp<int>(y, mi.rcMonitor.top, std::max<int>(mi.rcMonitor.top, mi.rcMonitor.bottom - h));
    // A minimized window ignores the resize (it only moves its minimized spot), and restoring it
    // afterwards would bring back the old settings size. Set the restored rect first.
    if (IsIconic(app::g_hwnd)) {
        WINDOWPLACEMENT wpl{ sizeof wpl };
        GetWindowPlacement(app::g_hwnd, &wpl);
        LONG ox = mi.rcWork.left - mi.rcMonitor.left, oy = mi.rcWork.top - mi.rcMonitor.top;   // workspace coords
        wpl.rcNormalPosition = { x - ox, y - oy, x - ox + w, y - oy + h };
        wpl.showCmd = SW_SHOWNOACTIVATE;
        wpl.flags = 0;
        SetWindowPlacement(app::g_hwnd, &wpl);
    }
    // Resize/show without activating; the caller activates exactly once.
    SetWindowPos(app::g_hwnd, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

static void OpenPanel(HWND roblox, Mode kind) {
    if (g_mode == kind) return;
    if (IsPanel()) {                // the other panel is open: swap in place
        g_mode = kind;
        PlacePanel(g_panelReturn && IsWindow(g_panelReturn) ? g_panelReturn : roblox, kind);
        media::SetFast(kind == Mode::Music);
        ui::ResetAnim();
        return;
    }
    g_prevMode = g_mode;
    g_prevVisible = IsWindowVisible(app::g_hwnd) && !IsIconic(app::g_hwnd);
    g_prevIconic = IsWindowVisible(app::g_hwnd) && IsIconic(app::g_hwnd);
    g_panelReturn = roblox;
    g_mode = kind;
    g_panelOpenedAt = GetTickCount64();
    PlacePanel(roblox, kind);
    media::SetFast(kind == Mode::Music);
    ui::ResetAnim();
    ImGui::GetIO().ClearEventsQueue();
    ImGui::GetIO().ClearInputKeys();
    ForceForeground(app::g_hwnd);
    util::Log("panel %d opened, foreground=%d", (int)kind, GetForegroundWindow() == app::g_hwnd);
    filters::SetForce(true);   // keep the game's filter on while the panel has focus
}

namespace app {
ID3D11Device* Device() { return g_dev; }
bool MusicPanelOpen() { return g_mode == Mode::Music && IsWindowVisible(g_hwnd); }
void RequestMusic(MusicAction a) { PostMessageW(g_hwnd, WM_APP + 30, (WPARAM)a, 0); }
void Minimize() { ShowWindow(g_hwnd, SW_MINIMIZE); }
void HideToTray() { util::Log("HideToTray (mode=%d)", (int)g_mode); ShowWindow(g_hwnd, SW_HIDE); }
void RequestExit() { g_quit = true; }
void SetMultiInstance(bool on) {
    {
        std::lock_guard lk(config::Mutex());
        config::Get().multiInstance = on;
    }
    if (on) g_multiConflict = !multi::Enable();
    else { multi::Disable(); g_multiConflict = false; }
    config::Save();
}
void OpenSettings() { SetMode(Mode::Full); }
void LaunchFromStart() {
    MarkLaunchStart();
    g_startLaunching = true;
    g_launchSession = true;
    g_splashSince = GetTickCount64();
    launcher::ClearError();
    launcher::Queue("");
}
void BackToStart() { g_startLaunching = false; launcher::ClearError(); ui::ResetAnim(); }
// "What's new" is due once after an update (not for brand-new installs, which mark it seen in setup).
static bool WhatsNewPending() {
    std::lock_guard lk(config::Mutex());
    const Profile& p = config::Get().profile;
    return p.setupDone && p.noticeSeen && setup::CompareVersions(p.lastVersion, setup::kVersion) < 0;
}
static Mode HomeMode() {
    std::lock_guard lk(config::Mutex());
    return config::Get().showStartMenu ? Mode::Start : Mode::Full;
}
static void ShowWhatsNew(Mode back, bool fromApp) {
    {
        std::lock_guard lk(config::Mutex());
        config::Get().profile.lastVersion = setup::kVersion;   // seen once it's been shown, however it's closed
    }
    if (!g_noShow) config::Save();   // (offscreen test renders never write settings)
    g_newsReturn = back;
    ui::SetWhatsNewFromApp(fromApp);
    SetMode(Mode::WhatsNew);
}
// Opening Noirstrap (tray, shortcut): the release notes first if an update just landed.
static void ShowHome(Mode m) {
    if (WhatsNewPending()) ShowWhatsNew(m, false);
    else SetMode(m);
}
void FinishSetup() {
    config::Save();
    ShowHome(HomeMode());
}
void OpenWhatsNew() { ShowWhatsNew(g_mode == Mode::WhatsNew ? g_newsReturn : g_mode, g_mode == Mode::Full); }
void CloseWhatsNew() { SetMode(g_newsReturn == Mode::WhatsNew ? HomeMode() : g_newsReturn); }
bool StartLaunching() { return g_startLaunching; }
HWND PanelGame() { return IsPanel() && g_panelReturn && IsWindow(g_panelReturn) ? g_panelReturn : nullptr; }
// Starts a fresh copy that waits for this one to quit (it holds the single-instance lock), then quits.
void Restart() {
    std::wstring args = L"--after " + std::to_wstring(GetCurrentProcessId());
    if (util::Sandboxed()) args += L" --sandbox \"" + util::LocalAppData().parent_path().wstring() + L"\"";
    ShellExecuteW(nullptr, L"open", util::ExePath().c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
    g_quit = true;
}

void ClosePanel() {
    if (!IsPanel()) return;
    util::Log("ClosePanel (prevVisible=%d prevIconic=%d prevMode=%d)", g_prevVisible, g_prevIconic, (int)g_prevMode);
    filters::SetForce(false);
    media::SetFast(false);
    config::Save();
    g_mode = g_prevMode;
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (g_prevIconic) {
        // it was minimized: back on the taskbar at its own size, not gone
        RECT r = CenteredRect(g_mode);
        SetWindowPos(g_hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(g_hwnd, SW_SHOWMINNOACTIVE);
    }
    else if (!g_prevVisible) ShowWindow(g_hwnd, SW_HIDE);
    else {
        // go back to the old size, behind the game
        SIZE b = BaseSize(g_mode);
        int w = (int)(b.cx * g_dpi), h = (int)(b.cy * g_dpi);
        MONITORINFO mi{ sizeof mi };
        GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        RECT wa = mi.rcWork;
        SetWindowPos(g_hwnd, g_panelReturn && IsWindow(g_panelReturn) ? g_panelReturn : HWND_BOTTOM,
                     wa.left + (wa.right - wa.left - w) / 2, wa.top + (wa.bottom - wa.top - h) / 2, w, h, SWP_NOACTIVATE);
    }
    if (g_panelReturn && IsWindow(g_panelReturn)) ForceForeground(g_panelReturn);
    g_panelReturn = nullptr;
}
}

// ------------------------------------------------------------------ tray
static void TrayAdd(HICON icon) {
    g_nid.cbSize = sizeof g_nid;
    g_nid.hWnd = app::g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = icon;
    wcscpy_s(g_nid.szTip, L"Noirstrap");
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

static void TrayBalloon(const wchar_t* title, const std::wstring& text) {
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    wcscpy_s(n.szInfoTitle, title);
    wcsncpy_s(n.szInfo, text.c_str(), _TRUNCATE);
    n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

static void TrayMenu() {
    bool filtersOn;
    { std::lock_guard lk(config::Mutex()); filtersOn = config::Get().filtersEnabled; }
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, util::Widen(lang::T("Open Noirstrap")).c_str());
    AppendMenuW(m, MF_STRING, 2, util::Widen(lang::T("Launch Roblox")).c_str());
    // Play: favorites first, then the most recent games
    std::vector<games::Played> quick;
    {
        auto hist = games::History();
        for (auto& g : hist) if (g.favorite && quick.size() < 8) quick.push_back(g);
        for (auto& g : hist) if (!g.favorite && quick.size() < 8 && g.placeId) quick.push_back(g);
    }
    if (!quick.empty()) {
        HMENU sub = CreatePopupMenu();
        for (size_t i = 0; i < quick.size(); ++i) {
            std::wstring label = util::Widen((quick[i].favorite ? "\xE2\x98\x85  " : "") + (quick[i].name.empty() ? std::string("Game") : quick[i].name));
            AppendMenuW(sub, MF_STRING, 100 + (UINT)i, label.c_str());
        }
        AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, util::Widen(lang::T("Play")).c_str());
    }
    AppendMenuW(m, MF_STRING, 6, util::Widen(lang::T("Arrange windows")).c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (overlay::Shown() ? MF_CHECKED : 0), 3, util::Widen(lang::T("Show overlay")).c_str());
    AppendMenuW(m, MF_STRING | (filtersOn ? MF_CHECKED : 0), 4, util::Widen(lang::T("Screen filters")).c_str());
    AppendMenuW(m, MF_STRING, 5, util::Widen(lang::T("Check for Roblox update")).c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 9, util::Widen(lang::T("Exit")).c_str());
    POINT pt; GetCursorPos(&pt);
    SetForegroundWindow(app::g_hwnd);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, app::g_hwnd, nullptr);
    DestroyMenu(m);
    switch (cmd) {
        case 1: app::ShowHome(Mode::Full); break;
        case 2: launcher::Queue(""); break;
        case 3: overlay::Toggle(); break;
        case 4: { std::lock_guard lk(config::Mutex()); config::Get().filtersEnabled = !filtersOn; } config::Save(); break;
        case 5: launcher::QueueUpdateCheck(); break;
        case 6: sysmon::Arrange(0); break;
        case 9: g_quit = true; break;
        default:
            if (cmd >= 100 && cmd < 100 + (int)quick.size()) launcher::Queue(games::PlayUri(quick[cmd - 100].placeId));
    }
}

static HWND RobloxForeground() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    for (auto& r : sysmon::Get().roblox) if (r.pid == pid) return r.hwnd ? r.hwnd : fg; // main window, not a helper
    return nullptr;
}

// ------------------------------------------------------------------ wndproc
static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(h, msg, wp, lp)) return 1;
    switch (msg) {
    case WM_NCCALCSIZE:
        if (wp) return 0; // client area = whole window (borderless)
        break;
    case WM_NCHITTEST: {
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &pt);
        RECT rc; GetClientRect(h, &rc);
        float s = app::g_dpi;
        if (pt.x > rc.right - 100 * s && pt.y < 38 * s) return HTCLIENT;  // window buttons
        switch (g_mode) {
            case Mode::Splash: return HTCAPTION;
            case Mode::Start: return pt.x < 252 * s && !ui::OverStartLink((float)pt.x, (float)pt.y) ? HTCAPTION : HTCLIENT;   // drag by the icon side
            case Mode::Setup: case Mode::WhatsNew: return pt.y < 64 * s ? HTCAPTION : HTCLIENT;
            case Mode::Update: return pt.x < 210 * s || pt.y < 38 * s ? HTCAPTION : HTCLIENT;
            case Mode::Panel: case Mode::Afk: return pt.y < 80 * s ? HTCAPTION : HTCLIENT;
            case Mode::Music: return pt.y < 58 * s ? HTCAPTION : HTCLIENT;
            default: return (pt.y < 38 * s || (pt.x < 228 * s && pt.y < 90 * s)) ? HTCAPTION : HTCLIENT;
        }
    }
    case WM_SIZE:
        if (g_dev && wp != SIZE_MINIMIZED) {
            CleanupRT();
            g_swap->ResizeBuffers(0, LOWORD(lp), HIWORD(lp), DXGI_FORMAT_UNKNOWN, 0);
            CreateRT();
        }
        return 0;
    case WM_DPICHANGED: {
        app::g_dpi = HIWORD(wp) / 96.f;
        ui::ApplyTheme(app::g_dpi);
        RECT* r = (RECT*)lp;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_ACTIVATE:
        // clicking back into the game closes the filter panel, like NVIDIA's overlay
        if (IsPanel()) {
            wchar_t cls[64] = {}; if (lp) GetClassNameW((HWND)lp, cls, 64);
            util::Log("panel WM_ACTIVATE state=%d other=%p (%s) age=%llums", LOWORD(wp), (void*)lp, util::Narrow(cls).c_str(), GetTickCount64() - g_panelOpenedAt);
        }
        // Deferred: while the panel is being brought up, Windows can bounce activation
        // (active -> inactive -> active) when the settings window was already open.
        // WM_APP+9 only closes if focus is still elsewhere once things settle.
        if (LOWORD(wp) == WA_INACTIVE && IsPanel()) PostMessageW(h, WM_APP + 9, 0, 0);
        break;
    case WM_TIMER:
        if (wp == 9) { KillTimer(h, 9); PostMessageW(h, WM_APP + 9, 0, 0); return 0; }
        if (wp == 77) { hotkeys::Update(); return 0; }   // follow focus: shortcuts only while Roblox / Noirstrap is in front
        break;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE && IsPanel()) { app::ClosePanel(); return 0; }
        break;
    case WM_APP + 9: {
        if (!IsPanel() || GetForegroundWindow() == h) return 0;   // focus came back: it was a bounce
        uint64_t age = GetTickCount64() - g_panelOpenedAt;
        if (age < 400) { SetTimer(h, 9, (UINT)(450 - age), nullptr); return 0; }  // re-check once settled
        g_panelReturn = nullptr;   // user clicked somewhere else: leave focus where they put it
        app::ClosePanel();
        return 0;
    }
    case hotkeys::WM_NOIR_HOTKEY:
        if (wp == hotkeys::kOverlay) overlay::Toggle();
        else if (wp == hotkeys::kReplay) replay::Save();
        else if (wp == hotkeys::kCrosshair) crosshair::Toggle();
        else if (wp == hotkeys::kTimerShow) speedrun::ToggleShown();
        else if (wp == hotkeys::kTimerCycle) speedrun::Cycle();
        else if (wp == hotkeys::kRejoin) games::RejoinNow();
        else if (wp == hotkeys::kAfkPanel) {   // anti-AFK: stops it when it's running, else opens / closes the panel
            if (afk::Target() && g_mode != Mode::Afk) {
                afk::End();
                card::Spec sp; sp.kind = card::kInfo; sp.title = lang::T("Anti-AFK off"); sp.seconds = 2;
                sp.anchor = afk::Target() ? afk::Target() : RobloxForeground();
                card::Show(sp);
            }
            else if (g_mode == Mode::Afk) app::ClosePanel();
            else if (IsPanel()) OpenPanel(g_panelReturn, Mode::Afk);
            else if (HWND rb = RobloxForeground()) OpenPanel(rb, Mode::Afk);
        }
        else if (wp == hotkeys::kFilterPanel || wp == hotkeys::kMusicPanel) {
            Mode kind = wp == hotkeys::kMusicPanel ? Mode::Music : Mode::Panel;
            bool preferMini;
            { std::lock_guard lk(config::Mutex()); preferMini = config::Get().profile.musicMini; }
            if (kind == Mode::Music && mini::Active()) mini::Close();   // Alt+M quits the mini player (it reopens mini)
            else if (g_mode == kind) app::ClosePanel();            // same key again: close
            else if (kind == Mode::Music && preferMini) {           // last used minimized: come back minimized
                if (IsPanel()) app::ClosePanel();
                mini::Open();
            }
            else if (IsPanel()) OpenPanel(g_panelReturn, kind);   // other panel open: swap
            else if (HWND rb = RobloxForeground()) OpenPanel(rb, kind);
        }
        return 0;
    case WM_EXITSIZEMOVE:
        SavePanelPos();
        return 0;
    case WM_APP + 30:   // music panel <-> mini player (queued so it runs outside either ImGui frame)
        if (wp == app::kMusicMinimize || wp == app::kMusicExpand) {   // remember the form for the next Alt+M
            { std::lock_guard lk(config::Mutex()); config::Get().profile.musicMini = wp == app::kMusicMinimize; }
            config::Save();
        }
        if (wp == app::kMusicMinimize) {
            if (g_mode == Mode::Music) app::ClosePanel();   // gives focus back to the game
            mini::Open();
        } else if (wp == app::kMusicExpand) {
            HWND rb = RobloxForeground();
            mini::Close();
            if (rb) OpenPanel(rb, Mode::Music);
        } else if (wp == app::kMusicCloseMini) mini::Close();
        return 0;
    case WM_HOTKEY:
        if (hotkeys::OnHotKey(wp)) return 0;   // F8 / Alt+X / Alt+M (registered only while Roblox is in front)
        if (wp == 1) overlay::Toggle();
        return 0;
    case launcher::kMsgUpdated: {
        std::string v = launcher::LastUpdatedVersion();
        TrayBalloon(L"Roblox updated", L"Installed " + util::Widen(v) + L" in the background.");
        ui::Toast("Roblox updated to " + v);
        return 0;
    }
    case WM_COPYDATA: {
        auto* cd = (COPYDATASTRUCT*)lp;
        if (cd->dwData == COPY_LAUNCH) {
            std::string uri((const char*)cd->lpData, cd->cbData);
            launcher::ClearError();
            launcher::Queue(uri);
            if (!IsWindowVisible(h)) { g_launchSession = g_launchSession || !g_userOpened; ShowSplash(); }
        } else if (cd->dwData == COPY_SHOW) {
            // Noirstrap.exe opened again (e.g. from the desktop) while already running:
            // show the start menu, which offers "Launch another instance" when clients are open.
            if (IsPanel()) app::ClosePanel();
            bool start;
            bool setupDone;
            { std::lock_guard lk(config::Mutex()); start = config::Get().showStartMenu; setupDone = config::Get().profile.setupDone; }
            bool noticeSeen;
            { std::lock_guard lk(config::Mutex()); noticeSeen = config::Get().profile.noticeSeen; }
            if (!setupDone) { SetMode(Mode::Setup); ui::StartIntro(); return TRUE; }
            if (!noticeSeen) { ui::TestSetSetupStep(2); SetMode(Mode::Setup); ui::StartIntro(); return TRUE; }
            if (start) {
                bool launching = launcher::Busy() && !launcher::Updating();
                if (!launching) { g_startLaunching = false; launcher::ClearError(); }   // keep showing an install in progress
                app::ShowHome(Mode::Start);
                ui::StartIntro();   // the launch animation plays every time Noirstrap is opened
            }
            else { app::ShowHome(Mode::Full); ui::StartIntro(); }
        }
        return TRUE;
    }
    case WM_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK) app::ShowHome(Mode::Full);
        else if (LOWORD(lp) == WM_RBUTTONUP) TrayMenu();
        return 0;
    case WM_CLOSE:
        if (IsPanel()) app::ClosePanel(); else app::HideToTray();
        return 0;
    case WM_ENDSESSION:
        if (wp) filters::Stop();   // put the display gamma back before Windows logs off
        return 0;
    case WM_APP + 20:          // uninstaller asks us to quit
        g_quit = true;
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// ------------------------------------------------------------------ shared window setup
static void StyleWindow(HWND h) {
    BOOL dark = TRUE;
    DwmSetWindowAttribute(h, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
    int corner = 2; /*DWMWCP_ROUND*/
    DwmSetWindowAttribute(h, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof corner);
    COLORREF borderCol = RGB(44, 44, 44);
    DwmSetWindowAttribute(h, 34 /*DWMWA_BORDER_COLOR*/, &borderCol, sizeof borderCol);
    MARGINS m{ 0, 0, 0, 1 };
    DwmExtendFrameIntoClientArea(h, &m); // keeps the DWM drop shadow on a borderless window
}

static ImFont* LoadFont(ImGuiIO& io, const char* file, float size, const char* fallback = nullptr);
static ui::Fonts LoadUiFonts(ImGuiIO& io) {
    ui::Fonts f;
    f.body = LoadFont(io, "segoeui.ttf", 16.5f);
    f.semi = LoadFont(io, "seguisb.ttf", 16.5f, "segoeuib.ttf");
    f.title = LoadFont(io, "segoeuib.ttf", 30.f);
    f.brand = LoadFont(io, "seguibl.ttf", 26.f, "segoeuib.ttf");
    f.tiny = LoadFont(io, "seguisb.ttf", 13.f, "segoeui.ttf");
    f.hero = LoadFont(io, "seguibl.ttf", 64.f, "segoeuib.ttf");
    io.FontDefault = f.body;
    return f;
}

// ------------------------------------------------------------------ updater
// A newer Noirstrap.exe was run over an older install. The update screen shows while a worker
// closes the old version (once Roblox is closed, unless the user says go now), swaps the exe and
// starts the new one. Nothing here saves settings: the old version still owns them until it quits.
struct UpdJob {
    std::mutex m;
    int step = 0;
    bool waiting = false, failed = false, done = false, closedOld = false;
    std::string err;
    std::atomic<bool> force{ false }, quit{ false };
};

static void UpdateWorker(UpdJob* j, bool ignoreRoblox, int fakeWaitMs) {
    auto hold = [&](uint64_t since, int ms) { while (!j->quit && GetTickCount64() - since < (uint64_t)ms) Sleep(25); };
    auto fail = [&](const std::string& e) { std::lock_guard lk(j->m); j->failed = true; j->err = e; };
    uint64_t t0 = GetTickCount64();
    if (setup::RunningPid()) {
        for (;;) {   // never pull Noirstrap out from under a game: wait until every client is closed
            bool wait = !j->force && setup::RunningPid() &&
                        ((!ignoreRoblox && sysmon::RobloxCount() > 0) || GetTickCount64() - t0 < (uint64_t)fakeWaitMs);
            { std::lock_guard lk(j->m); j->waiting = wait; }
            if (!wait || j->quit) break;
            Sleep(600);
        }
        if (j->quit) return;
        if (!setup::CloseRunning(10000)) { fail(lang::T("The old Noirstrap didn't close.")); return; }
        std::lock_guard lk(j->m); j->closedOld = true;
    }
    hold(t0, 900);
    { std::lock_guard lk(j->m); j->step = 1; }
    uint64_t t1 = GetTickCount64();
    std::string err;
    if (!setup::PlaceExe(err)) { fail(err); return; }
    hold(t1, 900);
    { std::lock_guard lk(j->m); j->step = 2; }
    hold(GetTickCount64(), 650);
    std::lock_guard lk(j->m); j->step = 3; j->done = true;
}

static int RunUpdater(HINSTANCE hInst, const setup::UpdatePlan& plan, const std::wstring& args, const std::wstring& shots, bool ignoreRoblox, int fakeWaitMs, bool silent = false) {
    config::Load();
    lang::Set(config::Get().profile.lang);
    theme::Apply(config::Get().theme);
    ui::ApplyMotion(config::Get().motion);
    util::Log("update: %s -> %s%s", plan.from.empty() ? "(pre-1.9)" : plan.from.c_str(), plan.to.c_str(), plan.sameVersion ? " (new build)" : "");
    std::wstring cls = util::Sandboxed() ? L"NoirstrapUpdate.Sandbox" : L"NoirstrapUpdate";
    if (HWND other = FindWindowW(cls.c_str(), nullptr)) {   // already updating (exe opened twice): bring that one back
        DWORD pid = 0; GetWindowThreadProcessId(other, &pid);
        AllowSetForegroundWindow(pid);
        ShowWindow(other, SW_SHOW); SetForegroundWindow(other);
        return 0;
    }
    const bool test = !shots.empty();
    HICON icon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    WNDCLASSEXW wc{ sizeof wc };
    wc.style = CS_CLASSDC; wc.lpfnWndProc = WndProc; wc.hInstance = hInst;
    wc.hIcon = icon; wc.hIconSm = icon; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = cls.c_str();
    RegisterClassExW(&wc);
    app::g_hwnd = CreateWindowExW(WS_EX_APPWINDOW, cls.c_str(), util::Widen(lang::T("Updating Noirstrap")).c_str(),
                                  WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr, hInst, nullptr);
    app::g_dpi = GetDpiForWindow(app::g_hwnd) / 96.f;
    StyleWindow(app::g_hwnd);

    UpdJob job;
    std::thread worker(UpdateWorker, &job, ignoreRoblox, fakeWaitMs);
    bool ui = !silent && CreateDevice(app::g_hwnd);   // silent: the self-updater, nothing on screen
    if (ui) {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        ui::Init(LoadUiFonts(io));
        ui::ApplyTheme(app::g_dpi);
        ImGui_ImplWin32_Init(app::g_hwnd);
        ImGui_ImplDX11_Init(g_dev, g_ctx);
        g_mode = Mode::Update;
        if (test) g_noShow = true;
        PlaceCentered();
        ui::ResetAnim();
        if (!test) ForceForeground(app::g_hwnd);
    }

    ui::UpdateView v;
    v.from = plan.from; v.to = plan.to; v.sameVersion = plan.sameVersion;
    uint64_t doneAt = 0;
    bool hidden = !ui, cancelled = false;
    int shot = 0;
    const double shotAt[] = { 0.45, 1.3, 2.2 };
    while (!g_quit) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) g_quit = true;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (g_quit) break;
        {
            std::lock_guard lk(job.m);
            v.step = job.step; v.waiting = job.waiting; v.failed = job.failed; v.err = job.err;
        }
        if (v.step >= 3 && !doneAt) doneAt = GetTickCount64();
        // done: a moment on "You're on 2.0", then hand over (straight away when it ran in the background)
        if (doneAt && GetTickCount64() - doneAt > (hidden ? 0u : 1700u)) break;
        if (ui && !test && !IsWindowVisible(app::g_hwnd)) hidden = true;   // closed with X: carry on in the background
        if (v.failed && hidden) { cancelled = true; break; }
        bool visible = ui && (test || (IsWindowVisible(app::g_hwnd) && !IsIconic(app::g_hwnd)));
        if (!visible) { MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT); continue; }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        ui::DrawUpdate(v);
        ImGui::Render();
        float clear[4]; theme::ClearColor(clear);
        theme::Remap(ImGui::GetDrawData());
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_ctx->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (v.hideRequested) { v.hideRequested = false; ShowWindow(app::g_hwnd, SW_HIDE); hidden = true; }
        if (v.forceRequested) { v.forceRequested = false; job.force = true; util::Log("update: going now, Roblox stays open"); }
        if (v.closeRequested) { cancelled = true; break; }
        if (test && shot < 3 && ImGui::GetTime() >= shotAt[shot]) { ++shot; SaveBackbuffer(shots + L"_" + std::to_wstring(shot) + L".bmp"); }
        if (test && doneAt && shot == 3 && GetTickCount64() - doneAt > 1000) { ++shot; SaveBackbuffer(shots + L"_done.bmp"); }
        if (test) Sleep(16); else g_swap->Present(1, 0);
    }
    job.quit = true;   // stops a worker that's still waiting for Roblox
    worker.join();
    bool ok = job.done, closedOld = job.closedOld;
    if (ui) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        CleanupDevice();
    }
    DestroyWindow(app::g_hwnd);
    if (ok) {
        util::Log("update: done, starting %s", setup::kVersion);
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // shortcuts are rewritten through COM
        setup::RefreshIcons();
        setup::LaunchInstalled(hidden ? args + L" --tray" : args);
        return 0;
    }
    util::Log("update: stopped (%s)", job.err.empty() ? "cancelled" : job.err.c_str());
    if (closedOld && !cancelled) setup::LaunchInstalled(args);   // put the old version back up rather than leave nothing running
    else if (closedOld) setup::LaunchInstalled(L"--tray");
    return 1;
}

// ------------------------------------------------------------------ entry
static std::string ParseUri(int argc, wchar_t** argv, bool& isProtocol) {
    isProtocol = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if ((a == L"-player" || a == L"--player") && i + 1 < argc) { isProtocol = true; return util::Narrow(argv[i + 1]); }
        if (a.rfind(L"roblox-player:", 0) == 0 || a.rfind(L"roblox:", 0) == 0) { isProtocol = true; return util::Narrow(a); }
    }
    return {};
}

static ImFont* LoadFont(ImGuiIO& io, const char* file, float size, const char* fallback) {
    std::string p = std::string("C:\\Windows\\Fonts\\") + file;
    if (GetFileAttributesA(p.c_str()) == INVALID_FILE_ATTRIBUTES && fallback) p = std::string("C:\\Windows\\Fonts\\") + fallback;
    if (GetFileAttributesA(p.c_str()) == INVALID_FILE_ATTRIBUTES) {
        ImFontConfig cfg; cfg.SizePixels = size;
        return io.Fonts->AddFontDefault(&cfg);
    }
    return io.Fonts->AddFontFromFileTTF(p.c_str(), size);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool isProtocol = false;
    std::string uri = ParseUri(argc, argv, isProtocol);
    bool installOnly = false, openSettings = false, uninstall = false, quiet = false, portable = false;
    std::wstring forwardArgs;   // everything we got, re-quoted, for the installed copy
    bool silentUpdate = false;  // started by the self-updater: update without showing a window
    bool selfUpdateTest = false;
    std::wstring selftestLog; std::string handshakeId;
    std::wstring gamesTest, modsPreview, replayOut, modsApplyDir, cardPreview; double replaySecs = 0;
    std::string modsCur, modsFont;
    bool mediaDump = false, musicPreview = false;
    std::wstring miniPreview; bool miniDrawer = false, langAudit = false;
    std::wstring shotPath; float shotAt = 0; bool forceEs = false; std::string testTheme, testMotion; std::string fakeNick; bool fakeSetup = false; int shotPage = -1; std::wstring testClip;
    bool trayStart = false, forceNews = false, updIgnoreRoblox = false; std::wstring updShots; int updFakeWait = 0;
    bool fakeLaunch = false; float fakeReadyAt = -1; std::wstring morphShots; DWORD afterPid = 0; bool afkShot = false; std::string palQuery; bool palShot = false; int setupStep = -1; std::wstring extrasTest;
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--install-only") == 0) installOnly = true;
        if (wcscmp(argv[i], L"--settings") == 0) openSettings = true;
        if (wcscmp(argv[i], L"--uninstall") == 0) uninstall = true;
        if (wcscmp(argv[i], L"--speedrun-shot") == 0 && i + 4 < argc) {   // test: the in-game timer panel as a PNG
            speedrun::TestShot(argv[i + 1], _wtof(argv[i + 2]), _wtoi(argv[i + 3]) != 0, _wtoi(argv[i + 4]), i + 5 < argc ? _wtoi(argv[i + 5]) : 0);
            return 0;
        }
        if (wcscmp(argv[i], L"--quiet") == 0) quiet = true;
        if (wcscmp(argv[i], L"--portable") == 0) portable = true;
        if (wcscmp(argv[i], L"--media-dump") == 0) mediaDump = true;
        if (wcscmp(argv[i], L"--music-preview") == 0) musicPreview = true;
        if (wcscmp(argv[i], L"--mini-preview") == 0 && i + 1 < argc) { miniPreview = argv[i + 1]; musicPreview = true; }
        if (wcscmp(argv[i], L"--mini-drawer") == 0) miniDrawer = true;
        if (wcscmp(argv[i], L"--ui-shot") == 0 && i + 2 < argc) { shotAt = (float)_wtof(argv[i + 1]); shotPath = argv[i + 2]; g_noShow = true; }
        if (wcscmp(argv[i], L"--es") == 0) forceEs = true;
        if (wcscmp(argv[i], L"--motion") == 0 && i + 1 < argc) testMotion = util::Narrow(argv[++i]);   // test: animation set (not saved)
        if (wcscmp(argv[i], L"--theme") == 0 && i + 1 < argc) testTheme = util::Narrow(argv[++i]);   // test: render in a theme (not saved)
        if (wcscmp(argv[i], L"--tray") == 0) trayStart = true;
        if (wcscmp(argv[i], L"--fake-launch") == 0) fakeLaunch = true;
        if (wcscmp(argv[i], L"--after") == 0 && i + 1 < argc) afterPid = (DWORD)_wtoi(argv[i + 1]);   // restart: wait for the old copy
        if (wcscmp(argv[i], L"--afk-panel") == 0) afkShot = true;
        if (wcscmp(argv[i], L"--afk-badge") == 0 && i + 1 < argc) { afk::PreviewBadge(argv[i + 1]); return 0; }   // test: badge to PNG
        if (wcscmp(argv[i], L"--extras-test") == 0 && i + 1 < argc) extrasTest = argv[i + 1];   // test: backup round trip + game shortcut
        if (wcscmp(argv[i], L"--palette") == 0 && i + 1 < argc) { palShot = true; palQuery = util::Narrow(argv[i + 1]); }   // test: Ctrl+K open
        if (wcscmp(argv[i], L"--setup-step") == 0 && i + 1 < argc) setupStep = _wtoi(argv[i + 1]);                              // test: draw the anti-AFK panel                       // test: start menu launch scene
        if (wcscmp(argv[i], L"--fake-ready-at") == 0 && i + 1 < argc) fakeReadyAt = (float)_wtof(argv[i + 1]);
        if (wcscmp(argv[i], L"--morph-shots") == 0 && i + 1 < argc) morphShots = argv[i + 1];  // test: start -> settings transition frames                  // updated in the background: start in the tray
        if (wcscmp(argv[i], L"--whats-new") == 0) forceNews = true;             // test: show the release notes
        if (wcscmp(argv[i], L"--update-shots") == 0 && i + 1 < argc) updShots = argv[i + 1];   // test: updater screen to BMPs
        if (wcscmp(argv[i], L"--update-ignore-roblox") == 0) updIgnoreRoblox = true;           // test: don't wait for Roblox
        if (wcscmp(argv[i], L"--update-fake-wait") == 0 && i + 1 < argc) updFakeWait = _wtoi(argv[i + 1]);   // test: act as if Roblox is open for N ms
        if (wcscmp(argv[i], L"--fake-setup") == 0 && i + 1 < argc) { fakeSetup = true; fakeNick = util::Narrow(argv[i + 1]); }
        if (wcscmp(argv[i], L"--page") == 0 && i + 1 < argc) shotPage = _wtoi(argv[i + 1]);
        if (wcscmp(argv[i], L"--clip") == 0 && i + 1 < argc) testClip = argv[i + 1];   // test: open the clip editor on this clip
        if (wcscmp(argv[i], L"--clip-export") == 0 && i + 4 < argc) {   // test: trim export, waited for
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            clipedit::TestExport(argv[i + 1], _wtof(argv[i + 2]), _wtof(argv[i + 3]), _wtoi(argv[i + 4]) != 0);
            return 0;
        }
        if (wcscmp(argv[i], L"--scroll") == 0 && i + 1 < argc) ui::TestSetScroll((float)_wtof(argv[i + 1]));
        if (wcscmp(argv[i], L"--lang-audit") == 0) { langAudit = true; musicPreview = true; miniPreview = L"audit-mini.bmp"; miniDrawer = true; }
        if (wcscmp(argv[i], L"--pretend-no-webview2") == 0) installer::PretendWebView2Missing(true);
        if (wcscmp(argv[i], L"--sandbox") == 0 && i + 1 < argc) util::SetSandbox(argv[i + 1]);
        if (wcscmp(argv[i], L"--discord-selftest") == 0 && i + 1 < argc) selftestLog = argv[i + 1];
        if (wcscmp(argv[i], L"--discord-handshake") == 0 && i + 1 < argc) handshakeId = util::Narrow(argv[i + 1]);
        if (wcscmp(argv[i], L"--games-selftest") == 0 && i + 1 < argc) gamesTest = argv[i + 1];
        if (wcscmp(argv[i], L"--mods-preview") == 0 && i + 1 < argc) modsPreview = argv[i + 1];
        if (wcscmp(argv[i], L"--card-preview") == 0 && i + 1 < argc) cardPreview = argv[i + 1];
        if (wcscmp(argv[i], L"--mods-apply") == 0 && i + 3 < argc) { modsApplyDir = argv[i + 1]; modsCur = util::Narrow(argv[i + 2]); modsFont = util::Narrow(argv[i + 3]); }
        if (wcscmp(argv[i], L"--replay-test") == 0 && i + 2 < argc) { replaySecs = _wtof(argv[i + 1]); replayOut = argv[i + 2]; }
        if (wcscmp(argv[i], L"--silent-update") == 0) { silentUpdate = true; continue; }
        if (wcscmp(argv[i], L"--selfupdate-test") == 0) selfUpdateTest = true;
        forwardArgs += (forwardArgs.empty() ? L"\"" : L" \"") + std::wstring(argv[i]) + L"\"";
    }
    LocalFree(argv);
    if (util::Sandboxed()) g_wndClass += L".Sandbox";

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (uninstall) return setup::Uninstall(quiet);
    if (!selftestLog.empty()) { discord::SelfTest(selftestLog); return 0; }
    if (!gamesTest.empty()) { config::Load(); lang::Set(config::Get().profile.lang); games::SelfTest(gamesTest); return 0; }
    if (!modsPreview.empty()) { mods::PreviewSheet(modsPreview); return 0; }
    if (!cardPreview.empty()) {   // test: the three kinds of card, rendered to PNGs
        config::Load(); lang::Set(config::Get().profile.lang);
        card::Spec a; a.kind = card::kServer; a.title = "The Rake REMASTERED"; a.body = "New York City, New York, United States";
        a.sub = "by RVVZ"; a.buttons = { lang::T("Copy invite link") };
        games::Start();
        games::GameInfo(847722000);
        for (int i = 0; i < 50 && a.iconUrl.empty(); ++i) { Sleep(100); a.iconUrl = games::GameInfo(847722000).icon; }
        games::Stop();
        card::Preview(a, cardPreview + L"_server.png");
        card::Spec b; b.kind = card::kReconnect; b.title = lang::T("Connection lost"); b.body = "Rejoining in 4 s"; b.sub = "The Rake REMASTERED";
        b.buttons = { lang::T("Rejoin now"), lang::T("Cancel") }; b.countdown = 5;
        card::Preview(b, cardPreview + L"_reconnect.png");
        card::Spec c; c.kind = card::kReplay; c.title = lang::T("Clip saved"); c.body = "Last 30 s  ·  48.2 MB"; c.sub = "The Rake REMASTERED";
        c.buttons = { lang::T("Show in folder"), lang::T("Play") };
        card::Preview(c, cardPreview + L"_replay.png");
        return 0;
    }
    if (!modsApplyDir.empty()) {   // test: apply cursor/font ids ("-" = Roblox default) to a version folder
        ModsCfg m; m.cursor = modsCur == "-" ? "" : modsCur; m.font = modsFont == "-" ? "" : modsFont;
        mods::Apply(modsApplyDir, m);
        return 0;
    }
    if (!replayOut.empty()) { config::Load(); replay::SelfTest(replaySecs, replayOut); return 0; }
    if (selfUpdateTest) { config::Load(); selfupdate::Test(); return 0; }
    if (!extrasTest.empty() && util::Sandboxed()) {   // rewrites settings: sandbox only
        config::Load();
        config::Get().profile.nickname = "BackupTester"; config::Get().afk.mode = 1; config::Save();
        util::MakeDirs(util::AppDir() / L"Mods" / L"Cursors");
        util::WriteFileBytes(util::AppDir() / L"Mods" / L"Cursors" / L"mine.png", std::string("fake-png!"));
        std::string err;
        bool ex = backup::Export(extrasTest, err);
        config::Get().profile.nickname = "Changed"; config::Get().afk.mode = 0; config::Save();
        std::error_code ec; fs::remove(util::AppDir() / L"Mods" / L"Cursors" / L"mine.png", ec);
        bool st = backup::Stage(extrasTest, err);
        backup::ApplyPending();
        config::Load();
        util::Log("extras-test: export=%d stage=%d nick=%s afkMode=%d cursorBack=%d err=%s", ex, st, config::Get().profile.nickname.c_str(),
                  config::Get().afk.mode, (int)fs::exists(util::AppDir() / L"Mods" / L"Cursors" / L"mine.png", ec), err.c_str());
        std::string png;
        int code = http::Get("https://tr.rbxcdn.com/180DAY-019b4a190b1f0bf36ffd39be41f4b214/256/256/Image/Png/noFilter", png);
        bool sc = setup::MakeGameShortcut("The Rake REMASTERED", games::PlayUri(2413927524), png, err);
        util::Log("extras-test: icon http=%d bytes=%zu shortcut=%d err=%s", code, png.size(), sc, err.c_str());
        return 0;
    }
    if (!handshakeId.empty()) { discord::HandshakeTest(handshakeId); return 0; }
    if (mediaDump) {   // diagnostics: what Windows' media controls report (noirstrap.log)
        media::Start(); media::SetFast(true);
        Sleep(3000);
        auto s = media::Get();
        util::Log("media: available=%d sessions=%d robloxVol=%.2f", s.available, (int)s.sessions.size(), s.robloxVolume);
        for (auto& x : s.sessions)
            util::Log("media:  [%s] app=%s playing=%d '%s' by '%s' (%s) %.0f/%.0fs seek=%d next=%d prev=%d shuf=%d rep=%d art=%d vol=%.2f peak=%.2f cur=%d",
                      x.appId.c_str(), x.app.c_str(), x.playing, x.title.c_str(), x.artist.c_str(), x.album.c_str(), x.Position(media::Now()), x.dur,
                      x.canSeek, x.canNext, x.canPrev, x.canShuffle, x.canRepeat, x.art != 0, x.volume, x.peak, x.current);
        media::Stop();
        return 0;
    }

    // First run from Downloads / Desktop / wherever: put ourselves in %LOCALAPPDATA%\Noirstrap
    // (shortcuts + Apps entry) and continue from there.
    // Running a newer exe over an older install updates it (the update screen); an older exe hands over to the newer install.
    if (!installOnly && !portable) {
        setup::UpdatePlan plan = setup::PlanUpdate();
        if (plan.what == setup::Handover::Update) return RunUpdater(hInst, plan, forwardArgs, updShots, updIgnoreRoblox, updFakeWait, silentUpdate);
        if (plan.what == setup::Handover::UseInstalled)
            util::Log("setup: the installed Noirstrap (%s) is newer than this exe (%s), using it", plan.from.c_str(), plan.to.c_str());
        if (setup::InstallAndRelaunch(forwardArgs)) return 0;
    }

    // Diagnostics: install/update the client headlessly and exit (result in noirstrap.log)
    if (installOnly) {
        int lastPct = -10;
        auto r = installer::EnsureLatest([&](const std::string& s, float f) {
            int pct = (int)(f * 100);
            if (f < 0 || pct >= lastPct + 10) { lastPct = pct; util::Log("install: %s (%d%%)", s.c_str(), pct); }
        });
        util::Log("install-only: ok=%d fallback=%d version=%s err=%s", r.ok, r.fallback, r.version.c_str(), r.err.c_str());
        return r.ok && !r.fallback ? 0 : 1;
    }

    if (afterPid) {   // restarted by the app itself (restore a backup): let the old copy finish quitting first
        if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, afterPid)) { WaitForSingleObject(h, 15000); CloseHandle(h); }
    }

    // Single instance: forward to the running Noirstrap (which holds the multi-instance lock)
    HANDLE self = CreateMutexW(nullptr, FALSE, util::Sandboxed() ? L"Local\\Noirstrap.Main.Sandbox" : L"Local\\Noirstrap.Main");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = nullptr;
        for (int i = 0; i < 40 && !other; ++i) { other = FindWindowW(g_wndClass.c_str(), nullptr); if (!other) Sleep(50); }
        if (other) {
            DWORD pid = 0; GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            COPYDATASTRUCT cd{ isProtocol ? COPY_LAUNCH : COPY_SHOW, (DWORD)uri.size(), (void*)uri.data() };
            SendMessageTimeoutW(other, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 5000, nullptr);
        }
        return 0;
    }

    backup::ApplyPending();   // a restore chosen in Settings, applied before anything reads the settings
    config::Load();
    lang::Set(config::Get().profile.lang);
    if (forceEs) { lang::Set(lang::ES); config::Get().profile.lang = 1; }
    if (testTheme == "new") {   // test: a custom theme, selected, editor open
        CustomTheme t; t.id = "ctest"; t.name = "My theme 1"; t.bg = "#07070C"; t.mid = "#E0335F"; t.fg = "#FFFFFF";
        config::Get().theme.custom = { t };
    }
    if (!testMotion.empty()) config::Get().motion.set = testMotion;
    ui::ApplyMotion(config::Get().motion);
    if (!testTheme.empty()) config::Get().theme.active = testTheme == "new" ? "ctest" : testTheme;
    theme::Apply(config::Get().theme);
    if (fakeSetup) { auto& p = config::Get().profile; p.setupDone = true; p.noticeSeen = true; p.nickname = fakeNick; p.lastVersion = setup::kVersion; }
    if (forceNews) config::Get().profile.lastVersion.clear();
    if (langAudit) {
        lang::Set(lang::ES); lang::Audit(true);
        auto& c = config::Get();
        c.music = c.musicLink = c.discordPresence = c.overlay = c.filtersEnabled = true;
    }
    util::Log("Noirstrap %s start (protocol=%d, installed=%d, sandbox=%d)", setup::kVersion, isProtocol,
              setup::RunningInstalledCopy(), util::Sandboxed());
    setup::RefreshRegistration();
    { std::error_code ec; fs::remove(util::AppDir() / L"Noirstrap.old.exe", ec); }   // left behind by an in-place update
    protocol::AutoRegisterIfNeeded();   // fresh PC: make "Play" on roblox.com come here

    if (musicPreview) { config::Get().music = true; config::Get().musicLink = true; }
    else if (config::Get().multiInstance && shotPath.empty()) app::g_multiConflict = !multi::Enable();

    HICON icon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    WNDCLASSEXW wc{ sizeof wc };
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = icon; wc.hIconSm = icon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = g_wndClass.c_str();
    RegisterClassExW(&wc);

    app::g_hwnd = CreateWindowExW(WS_EX_APPWINDOW, g_wndClass.c_str(), L"Noirstrap", WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr, hInst, nullptr);
    app::g_dpi = GetDpiForWindow(app::g_hwnd) / 96.f;

    sysmon::Start();
    launcher::Start(app::g_hwnd);
    card::Start();
    games::Start();
    overlay::Start();
    crosshair::Start();
    speedrun::Start();
    selfupdate::Start([] { return app::g_hwnd && IsWindowVisible(app::g_hwnd) && !IsIconic(app::g_hwnd); });
    afk::Start();
    filters::Start();
    discord::Start();
    if (!musicPreview && shotPath.empty()) { hotkeys::Start(app::g_hwnd); SetTimer(app::g_hwnd, 77, 120, nullptr); }

    StyleWindow(app::g_hwnd);

    if (!CreateDevice(app::g_hwnd)) {
        MessageBoxW(nullptr, L"Couldn't initialise Direct3D 11.", L"Noirstrap", MB_ICONERROR);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    ui::Init(LoadUiFonts(io));
    ui::ApplyTheme(app::g_dpi);

    ImGui_ImplWin32_Init(app::g_hwnd);
    ImGui_ImplDX11_Init(g_dev, g_ctx);
    mini::Init(g_dev, g_ctx);
    if (!miniPreview.empty()) mini::SetPreview(miniPreview, miniDrawer);

    TrayAdd(icon);
    RegisterHotKey(app::g_hwnd, 1, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'O');

    if (isProtocol) { g_launchSession = true; launcher::Queue(uri); ShowSplash(); }
    else if (!miniPreview.empty()) {}   // test: only the offscreen mini player
    else if (musicPreview) {   // test: draw the music panel behind everything, never taking focus
        g_mode = Mode::Music; g_prevMode = Mode::Full; g_prevVisible = false;
        PlaceCentered(); ui::ResetAnim();
        SetWindowPos(app::g_hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    else {
        // Launch animation first, then it lifts away into: the first-run setup, settings or the start menu
        if (!config::Get().profile.setupDone) SetMode(Mode::Setup);
        else if (!config::Get().profile.noticeSeen) { ui::TestSetSetupStep(2); SetMode(Mode::Setup); }   // existing installs see the notice once
        else if (trayStart) {   // finished updating in the background: stay in the tray, release notes on next open
            g_mode = Mode::Full;
            std::string msg = lang::T("Now on %s. Open it to see what's new.");
            if (auto at = msg.find("%s"); at != std::string::npos) msg.replace(at, 2, setup::kVersion);
            TrayBalloon(util::Widen(lang::T("Noirstrap updated")).c_str(), util::Widen(msg));
        }
        else app::ShowHome(openSettings || !config::Get().showStartMenu ? Mode::Full : Mode::Start);
        if (!trayStart) ui::StartIntro();
    }

    if (shotPage >= 0) ui::TestSetPage(shotPage);
    if (!testClip.empty()) clipedit::Open(testClip);
    if (fakeLaunch) g_startLaunching = true;
    if (afkShot) { g_mode = Mode::Afk; PlaceCentered(); ui::ResetAnim(); }
    if (palShot) ui::TestOpenPalette(palQuery);
    if (setupStep >= 0) { g_mode = Mode::Setup; ui::TestSetSetupStep(setupStep); PlaceCentered(); }
    uint64_t lastRobloxSeen = GetTickCount64();
    while (!g_quit) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) g_quit = true;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (g_quit) break;

        uint64_t now = GetTickCount64();
        if (ui::ConsumeSaveRequest()) config::Save();

        // Music panel (experimental): the media reader only runs while it's turned on
        bool wantMedia;
        { std::lock_guard lk(config::Mutex()); wantMedia = config::Get().music; }
        if (wantMedia != g_mediaOn) {
            g_mediaOn = wantMedia;
            if (wantMedia) media::Start();
            else { if (g_mode == Mode::Music) app::ClosePanel(); mini::Close(); media::Stop(); }
        }
        bool wantLink;
        { std::lock_guard lk(config::Mutex()); wantLink = config::Get().music && config::Get().musicLink; }
        if (wantLink != g_linkOn) {
            g_linkOn = wantLink;
            if (wantLink) browserlink::Start(); else browserlink::Stop();
        }

        // Launch screens hold until Roblox's window is actually up (or 25 s after the client started),
        // play their finish, then tuck away into the tray
        bool launching = g_mode == Mode::Splash || (g_mode == Mode::Start && g_startLaunching);
        if (launching && IsWindowVisible(app::g_hwnd) && !launcher::Busy() && launcher::LastError().empty() &&
            launcher::LastLaunchTick() >= g_splashSince) {
            if (!g_readyAt && (RobloxWindows() > g_launchBaseWindows || now - launcher::LastLaunchTick() > 25000)) {
                g_readyAt = now;
                ui::LaunchReady();
            }
            if (g_readyAt && now - g_readyAt > 800) {
                g_readyAt = 0;
                app::HideToTray();
                if (g_mode == Mode::Start) { g_startLaunching = false; g_mode = Mode::Full; }
            }
        }

        // Optional: a launch from the settings window tucks it into the tray once the game is up
        {
            static uint64_t seenLaunch = 0, hideSince = 0;
            static int hideBase = 0;
            uint64_t ll = launcher::LastLaunchTick();
            bool hideOn;
            { std::lock_guard lk(config::Mutex()); hideOn = config::Get().hideOnLaunch; }
            if (ll != seenLaunch) {
                seenLaunch = ll;
                bool settingsUp = g_mode == Mode::Full && IsWindowVisible(app::g_hwnd) && !IsIconic(app::g_hwnd);
                hideSince = hideOn && settingsUp && !g_noShow ? ll : 0;
                hideBase = RobloxWindows();
            }
            if (hideSince) {
                bool up = RobloxWindows() > hideBase || now - hideSince > 25000;
                if (g_mode != Mode::Full || !IsWindowVisible(app::g_hwnd) || !launcher::LastError().empty()) hideSince = 0;
                else if (up && now - hideSince > 800) { hideSince = 0; util::Log("hide on launch"); app::HideToTray(); }
            }
        }

        if (app::g_multiConflict && sysmon::CachedCount() == 0 && !launcher::Busy()) { multi::Reacquire(); app::g_multiConflict = false; }

        // Auto-exit for launch sessions once every client is gone
        if (sysmon::CachedCount() > 0 || launcher::Busy()) lastRobloxSeen = now;
        bool exitIdle;
        { std::lock_guard lk(config::Mutex()); exitIdle = config::Get().exitWhenIdle; }
        if (g_launchSession && !g_userOpened && exitIdle && !IsWindowVisible(app::g_hwnd) && now - lastRobloxSeen > 20000) {
            util::Log("idle exit");
            break;
        }

        mini::Frame();   // minimized music player (its own window, shown over the game)

        // Instant replay follows the settings and whichever Roblox window you're in
        static uint64_t replayAt = 0;
        if (shotPath.empty() && !langAudit && now - replayAt > 500) { replayAt = now; replay::Update(); }

        StepMorph();
        bool visible = IsWindowVisible(app::g_hwnd) && !IsIconic(app::g_hwnd);
        if ((!visible || g_mode != Mode::Full) && clipedit::Playing()) clipedit::Pause();   // no sound from a clip nobody can see
        if (langAudit) {   // test: walk every screen in Spanish, offscreen, logging untranslated text
            static int frame = 0;
            const Mode seq[] = { Mode::Setup, Mode::Setup, Mode::Setup, Mode::Start, Mode::Splash, Mode::Full, Mode::Full, Mode::Full,
                                 Mode::Full, Mode::Full, Mode::Full, Mode::Full, Mode::Full, Mode::Full, Mode::Panel, Mode::Music,
                                 Mode::WhatsNew, Mode::Update, Mode::Afk };
            int st = frame++ / 12;
            if (st >= (int)(sizeof seq / sizeof seq[0])) { util::Log("lang-audit done"); break; }
            g_mode = seq[st];
            if (st < 3) ui::TestSetSetupStep(st);
            if (st >= 5 && st <= 13) ui::TestSetPage(st - 5);
            visible = true;
        }
        if (!shotPath.empty()) visible = true;   // test: render offscreen for --ui-shot
        if (!visible) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, mini::Active() ? 30 : 250, QS_ALLINPUT);
            continue;
        }

        // Music panel uses Space / arrows itself, so keyboard nav would fight it
        if (g_mode == Mode::Music || ui::PaletteOpen()) io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
        else io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ui::PreFrame();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        switch (g_mode) {
            case Mode::Start:  ui::DrawStart(); break;
            case Mode::Setup:  ui::DrawSetup(); break;
            case Mode::WhatsNew: ui::DrawWhatsNew(); break;
            case Mode::Update: {   // only reached by --lang-audit (the real updater has its own loop)
                static ui::UpdateView fv; fv.from = "1.9.0"; fv.to = setup::kVersion; fv.step = 0; fv.waiting = true;
                ui::DrawUpdate(fv);
                break;
            }
            case Mode::Splash: ui::DrawSplash(); break;
            case Mode::Panel:  ui::DrawPanel(); break;
            case Mode::Afk:    ui::DrawAfk(); break;
            case Mode::Music:  ui::DrawMusic(); break;
            default:           ui::Draw(); break;
        }
        ui::DrawIntro();   // launch animation over the first screen
        ui::DrawCover();   // screen-to-screen transition
        ImGui::Render();
        float clear[4]; theme::ClearColor(clear);
        theme::Remap(ImGui::GetDrawData());
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_ctx->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (fakeReadyAt >= 0 && ImGui::GetTime() >= fakeReadyAt) { fakeReadyAt = -1; ui::LaunchReady(); }
        if (!morphShots.empty()) {   // test (run on a hidden desktop): open settings from the start menu, grab frames
            static double trig = -1; static int k = 0;
            const double at[] = { 0.07, 0.3, 0.5, 0.62, 0.75, 1.3 };
            if (trig < 0 && ImGui::GetTime() > 2.8) { trig = ImGui::GetTime(); app::OpenSettings(); }
            if (trig >= 0 && k < 6 && ImGui::GetTime() - trig >= at[k]) { SaveBackbuffer(morphShots + L"_" + std::to_wstring(k) + L".bmp"); ++k; }
            if (k >= 6) break;
        }
        if (!shotPath.empty() && ImGui::GetTime() >= shotAt) { SaveBackbuffer(shotPath); break; }
        g_swap->Present(1, 0);

        // Background animation keeps running, but at ~30 fps when the window isn't focused
        if (GetForegroundWindow() != app::g_hwnd)
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 25, QS_ALLINPUT);
    }

    config::Save();
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    UnregisterHotKey(app::g_hwnd, 1);
    hotkeys::Stop();
    replay::Stop();
    discord::Stop();
    browserlink::Stop();
    media::Shutdown();
    filters::Stop();
    afk::Stop();
    crosshair::Stop();
    speedrun::Stop();
    selfupdate::Stop();
    overlay::Stop();
    games::Stop();
    card::Stop();
    launcher::Stop();
    sysmon::Stop();
    multi::Disable();

    mini::Shutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDevice();
    DestroyWindow(app::g_hwnd);
    CloseHandle(self);
    CoUninitialize();
    return 0;
}
