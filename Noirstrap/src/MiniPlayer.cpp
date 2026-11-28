#include "MiniPlayer.h"
#include "UI.h"
#include "App.h"
#include "Config.h"
#include "SysMonitor.h"
#include "Util.h"
#include <d3d11.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include "Theme.h"
#include <algorithm>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace mini {

static HWND g_wnd = nullptr;
static ImGuiContext* g_ctx = nullptr;
static ui::Fonts g_fonts{};
static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_dc = nullptr;
static ID3D11Texture2D* g_rt = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static ID3D11Texture2D* g_stage = nullptr;
static HDC g_memDC = nullptr;
static HBITMAP g_dib = nullptr;
static void* g_bits = nullptr;
static int g_w = 0, g_h = 0;

static bool g_on = false, g_shown = false, g_drawer = false, g_justOpened = false;
static float g_drawerT = 0;
static POINT g_card{};                 // card top-left, screen
static bool g_dragging = false;
static POINT g_dragStart{}, g_cardStart{};
static RECT g_area{};                  // Roblox client area on screen
static std::wstring g_preview;         // test: render offscreen and save frames here (BMP)
static int g_previewFrames = 0;

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;   // clicks never take focus from the game
    if (msg == WM_NCHITTEST) return HTCLIENT;
    if (g_ctx) {
        ImGuiContext* prev = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(g_ctx);
        LRESULT r = ImGui_ImplWin32_WndProcHandler(h, msg, wp, lp);
        ImGui::SetCurrentContext(prev);
        if (r) return r;
    }
    if (msg == WM_SETCURSOR) { SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE; }
    return DefWindowProcW(h, msg, wp, lp);
}

static ImFont* LoadFont(ImGuiIO& io, const char* file, float size, const char* fallback = nullptr) {
    std::string p = std::string("C:\\Windows\\Fonts\\") + file;
    if (GetFileAttributesA(p.c_str()) == INVALID_FILE_ATTRIBUTES && fallback) p = std::string("C:\\Windows\\Fonts\\") + fallback;
    if (GetFileAttributesA(p.c_str()) == INVALID_FILE_ATTRIBUTES) { ImFontConfig cfg; cfg.SizePixels = size; return io.Fonts->AddFontDefault(&cfg); }
    return io.Fonts->AddFontFromFileTTF(p.c_str(), size);
}

void Init(ID3D11Device* dev, ID3D11DeviceContext* dc) {
    g_dev = dev; g_dc = dc;
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = util::Sandboxed() ? L"NoirMiniPlayer.Sandbox" : L"NoirMiniPlayer";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"Noirstrap mini player",
                            WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);

    ImGuiContext* prev = ImGui::GetCurrentContext();
    g_ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(g_ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    g_fonts.body = LoadFont(io, "segoeui.ttf", 16.5f);
    g_fonts.semi = LoadFont(io, "seguisb.ttf", 16.5f, "segoeuib.ttf");
    g_fonts.title = LoadFont(io, "segoeuib.ttf", 30.f);
    g_fonts.brand = LoadFont(io, "seguibl.ttf", 26.f, "segoeuib.ttf");
    g_fonts.tiny = LoadFont(io, "seguisb.ttf", 13.f, "segoeui.ttf");
    g_fonts.hero = LoadFont(io, "seguibl.ttf", 64.f, "segoeuib.ttf");
    io.FontDefault = g_fonts.body;
    ui::ApplyTheme(app::g_dpi);
    ImGui_ImplWin32_Init(g_wnd);
    ImGui_ImplDX11_Init(g_dev, g_dc);
    ImGui::SetCurrentContext(prev);
}

static void FreeTargets() {
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
    if (g_rt) { g_rt->Release(); g_rt = nullptr; }
    if (g_stage) { g_stage->Release(); g_stage = nullptr; }
    if (g_dib) { DeleteObject(g_dib); g_dib = nullptr; }
    if (g_memDC) { DeleteDC(g_memDC); g_memDC = nullptr; }
    g_w = g_h = 0;
}

static bool EnsureTargets(int w, int h) {
    if (w == g_w && h == g_h && g_rt) return true;
    FreeTargets();
    D3D11_TEXTURE2D_DESC d{};
    d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &g_rt))) return false;
    g_dev->CreateRenderTargetView(g_rt, nullptr, &g_rtv);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &g_stage))) return false;
    HDC screen = GetDC(nullptr);
    g_memDC = CreateCompatibleDC(screen);
    BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB };
    g_dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &g_bits, nullptr, 0);
    SelectObject(g_memDC, g_dib);
    ReleaseDC(nullptr, screen);
    g_w = w; g_h = h;
    return g_dib != nullptr;
}

void Shutdown() {
    if (g_ctx) {
        ImGuiContext* prev = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(g_ctx);
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(g_ctx);
        g_ctx = nullptr;
        ImGui::SetCurrentContext(prev);
    }
    FreeTargets();
    if (g_wnd) { DestroyWindow(g_wnd); g_wnd = nullptr; }
}

void Open() { if (!g_on) { g_on = true; g_justOpened = true; } }
void Close() {
    g_on = false;
    g_dragging = false;
    if (g_shown) { ShowWindow(g_wnd, SW_HIDE); g_shown = false; }
}
bool Active() { return g_on; }
bool Shown() { return g_shown; }
void ToggleDrawer() { g_drawer = !g_drawer; }
bool DrawerOpen() { return g_drawer; }

// Main Roblox window when one is in front (the card only shows over the game).
static HWND RobloxInFront() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    for (auto& r : sysmon::Get().roblox) if (r.pid == pid) return r.hwnd ? r.hwnd : fg;
    return nullptr;
}

static void SavePos(int cw, int ch) {
    int fw = (g_area.right - g_area.left) - cw, fh = (g_area.bottom - g_area.top) - ch;
    std::lock_guard lk(config::Mutex());
    config::Get().miniFx = fw > 0 ? std::clamp((float)(g_card.x - g_area.left) / fw, 0.f, 1.f) : 1.f;
    config::Get().miniFy = fh > 0 ? std::clamp((float)(g_card.y - g_area.top) / fh, 0.f, 1.f) : 0.f;
}

void Frame() {
    HWND rb = g_on && !app::MusicPanelOpen() ? RobloxInFront() : nullptr;
    if (!g_preview.empty() && g_on) rb = GetDesktopWindow();   // test: draw over the primary screen, offscreen
    if (!rb || IsIconic(rb)) {
        if (g_shown) { ShowWindow(g_wnd, SW_HIDE); g_shown = false; }
        return;
    }
    const float S = app::g_dpi;
    const int cw = (int)(344 * S), ch = (int)(132 * S), dw = (int)(332 * S), dh = (int)(392 * S), gap = (int)(10 * S), pad = (int)(16 * S);

    if (g_preview.empty()) {
        RECT cr; GetClientRect(rb, &cr);
        POINT tl{ cr.left, cr.top }, br{ cr.right, cr.bottom };
        ClientToScreen(rb, &tl); ClientToScreen(rb, &br);
        g_area = { tl.x, tl.y, br.x, br.y };
    } else {
        MONITORINFO mi{ sizeof mi };
        GetMonitorInfoW(MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &mi);
        g_area = mi.rcWork;
    }

    if (!g_dragging) {
        float fx, fy;
        { std::lock_guard lk(config::Mutex()); fx = config::Get().miniFx; fy = config::Get().miniFy; }
        int m = (int)(14 * S);
        if (fx < 0 || fy < 0) { g_card = { g_area.right - cw - m, g_area.top + m }; }   // default: top right
        else {
            g_card = { g_area.left + (int)(fx * std::max<LONG>(0, (g_area.right - g_area.left) - cw)),
                       g_area.top + (int)(fy * std::max<LONG>(0, (g_area.bottom - g_area.top) - ch)) };
        }
    }

    // A click anywhere that isn't the card or the drawer (the game, another window) folds the drawer
    // away. Clicks on our transparent margins fall through to the game, so they count as outside.
    {
        static bool wasDown = false;
        bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
        if (down && !wasDown && g_drawer && g_shown && !g_dragging) {
            POINT p; GetCursorPos(&p);
            HWND under = WindowFromPoint(p);
            if (under != g_wnd) g_drawer = false;
        }
        wasDown = down;
    }

    // drawer unfolds away from the nearest screen edges
    static uint64_t lastTick = GetTickCount64();
    uint64_t nowTick = GetTickCount64();
    float dt = std::min(0.1f, (nowTick - lastTick) / 1000.f);
    lastTick = nowTick;
    g_drawerT = std::clamp(g_drawerT + (g_drawer ? 1 : -1) * dt / 0.22f, 0.f, 1.f);
    int acx = (g_area.left + g_area.right) / 2, acy = (g_area.top + g_area.bottom) / 2;
    bool left = g_card.x + cw / 2 > acx, up = g_card.y + ch / 2 > acy;
    RECT card{ g_card.x, g_card.y, g_card.x + cw, g_card.y + ch };
    RECT drawer{};
    drawer.left = left ? card.left - gap - dw : card.right + gap;
    drawer.top = up ? card.bottom - dh : card.top;
    drawer.right = drawer.left + dw; drawer.bottom = drawer.top + dh;
    RECT u = card;
    if (g_drawerT > 0) UnionRect(&u, &card, &drawer);
    InflateRect(&u, pad, pad);
    int W = u.right - u.left, H = u.bottom - u.top;
    if (!EnsureTargets(W, H)) return;
    bool preview = !g_preview.empty();
    SetWindowPos(g_wnd, HWND_TOPMOST, u.left, u.top, W, H, SWP_NOACTIVATE | (g_shown || preview ? 0 : SWP_SHOWWINDOW));
    g_shown = !preview;

    ImGuiContext* prev = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(g_ctx);
    ui::Fonts mainFonts = ui::SwapFonts(g_fonts);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ui::MiniLayout L;
    L.card = ImVec2((float)(card.left - u.left), (float)(card.top - u.top));
    L.cardSize = ImVec2((float)cw, (float)ch);
    L.drawer = ImVec2((float)(drawer.left - u.left), (float)(drawer.top - u.top));
    L.drawerSize = ImVec2((float)dw, (float)dh);
    L.drawerT = g_drawerT;
    L.drawerLeft = left; L.drawerUp = up;
    L.justOpened = g_justOpened;
    g_justOpened = false;
    ui::DrawMini(L);

    // drag the card by any spot that isn't a button
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 mp = io.MousePos;
    bool overCard = mp.x >= L.card.x && mp.y >= L.card.y && mp.x < L.card.x + cw && mp.y < L.card.y + ch;
    if (!g_dragging && ImGui::IsMouseClicked(0) && overCard && !ImGui::IsAnyItemHovered()) {
        g_dragging = true;
        GetCursorPos(&g_dragStart);
        g_cardStart = g_card;
    }
    if (g_dragging) {
        if (!ImGui::IsMouseDown(0)) { g_dragging = false; SavePos(cw, ch); config::Save(); }
        else {
            POINT p; GetCursorPos(&p);
            g_card = { g_cardStart.x + p.x - g_dragStart.x, g_cardStart.y + p.y - g_dragStart.y };
        }
    }

    ImGui::Render();
    const float clear[4] = { 0, 0, 0, 0 };
    g_dc->OMSetRenderTargets(1, &g_rtv, nullptr);
    g_dc->ClearRenderTargetView(g_rtv, clear);
    theme::Remap(ImGui::GetDrawData());
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    ui::SwapFonts(mainFonts);
    ImGui::SetCurrentContext(prev);

    // GPU -> layered window (ImGui's blending into a cleared target is already premultiplied)
    g_dc->CopyResource(g_stage, g_rt);
    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(g_dc->Map(g_stage, 0, D3D11_MAP_READ, 0, &map))) return;
    for (int y = 0; y < H; ++y) memcpy((uint8_t*)g_bits + (size_t)y * W * 4, (uint8_t*)map.pData + (size_t)y * map.RowPitch, (size_t)W * 4);
    g_dc->Unmap(g_stage, 0);
    if (preview) {   // composite over a game-ish grey and save as a 24-bit BMP every 30 frames
        if (++g_previewFrames % 30 == 0) {
            int rowB = (W * 3 + 3) & ~3;
            std::string img((size_t)rowB * H, '\0');
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const uint8_t* p = (const uint8_t*)g_bits + ((size_t)y * W + x) * 4;
                    uint8_t* o = (uint8_t*)&img[(size_t)(H - 1 - y) * rowB + x * 3];
                    for (int k = 0; k < 3; ++k) o[k] = (uint8_t)std::min(255, p[k] + 70 * (255 - p[3]) / 255);
                }
            BITMAPFILEHEADER fh{ 0x4D42, (DWORD)(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + img.size()), 0, 0,
                                 sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) };
            BITMAPINFOHEADER ih{ sizeof ih, W, H, 1, 24, BI_RGB };
            std::string f((const char*)&fh, sizeof fh);
            f.append((const char*)&ih, sizeof ih);
            f += img;
            util::WriteFileBytes(g_preview, f);
        }
        return;
    }
    POINT src{ 0, 0 }, dst{ u.left, u.top };
    SIZE sz{ W, H };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HDC screen = GetDC(nullptr);
    UpdateLayeredWindow(g_wnd, screen, &dst, &sz, g_memDC, &src, 0, &bf, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
}

}

namespace mini {
void SetPreview(const std::wstring& bmpPath, bool drawer) { g_preview = bmpPath; g_drawer = drawer; Open(); }
}
