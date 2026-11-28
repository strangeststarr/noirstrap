#include "Crosshair.h"
#include "Games.h"
#include "SysMonitor.h"
#include "Util.h"
#include <algorithm>
#include <thread>
#include <atomic>
#include <cmath>
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>

using namespace Gdiplus;

namespace crosshair {

static std::thread g_thread;
static std::atomic<bool> g_run{false};
static std::atomic<bool> g_shown{true};
static HWND g_wnd = nullptr;

const char* StyleName(int s) {
    switch (s) {
        case 0: return "Cross"; case 1: return "Dot"; case 2: return "Circle";
        case 3: return "T-shape"; case 4: return "Chevron"; case 5: return "Cross + circle";
    }
    return "Cross";
}

const char* KeyName(int idx) {
    switch (idx) { case 1: return "Alt + K"; case 2: return "Ctrl + Shift + H"; }
    return "Alt + H";
}

std::vector<Prim> Shape(const CrosshairCfg& c) {
    std::vector<Prim> p;
    float L = std::max(1.f, c.size), G = std::max(0.f, c.gap), T = std::max(1.f, c.thickness);
    auto line = [&](float x1, float y1, float x2, float y2) { p.push_back({ Prim::Line, x1, y1, x2, y2, 0 }); };
    switch (c.style) {
        case 1:  p.push_back({ Prim::Dot, 0, 0, 0, 0, std::max(1.f, T * 1.2f) }); break;
        case 2:  p.push_back({ Prim::Ring, 0, 0, 0, 0, G + L * 0.6f + 2 }); break;
        case 3:  line(-G - L, 0, -G, 0); line(G, 0, G + L, 0); line(0, G, 0, G + L); break;
        case 4:  line(-L, L * 0.6f + G * 0.3f, 0, G * 0.3f); line(0, G * 0.3f, L, L * 0.6f + G * 0.3f); break;
        case 5:  line(-G - L, 0, -G, 0); line(G, 0, G + L, 0); line(0, -G - L, 0, -G); line(0, G, 0, G + L);
                 p.push_back({ Prim::Ring, 0, 0, 0, 0, G + L + 4 }); break;
        default: line(-G - L, 0, -G, 0); line(G, 0, G + L, 0); line(0, -G - L, 0, -G); line(0, G, 0, G + L); break;
    }
    if (c.centerDot && c.style != 1) p.push_back({ Prim::Dot, 0, 0, 0, 0, std::max(1.f, T * 0.8f) });
    return p;
}

static void Render(const CrosshairCfg& c, const RECT& area, float k) {
    const int S = (int)std::ceil((std::max(c.size, 4.f) + c.gap + 10) * 2 * k + 16);
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), S, -S, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, dib);
    {
        Bitmap bmp(S, S, S * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.Clear(Color(0, 0, 0, 0));
        BYTE a = (BYTE)std::clamp(c.opacity * 255 / 100, 10, 255);
        Color col(a, (BYTE)(c.color >> 16), (BYTE)(c.color >> 8), (BYTE)c.color);
        Color outl((BYTE)(a * 0.85f), 0, 0, 0);
        float cx = S * 0.5f, cy = S * 0.5f, T = std::max(1.f, c.thickness) * k;
        auto prims = Shape(c);
        for (int pass = c.outline ? 0 : 1; pass < 2; ++pass) {
            float extra = pass == 0 ? 2.f * k : 0.f;
            Pen pen(pass == 0 ? outl : col, T + extra);
            pen.SetStartCap(LineCapSquare); pen.SetEndCap(LineCapSquare);
            SolidBrush br(pass == 0 ? outl : col);
            for (auto& p : prims) {
                if (p.kind == Prim::Line) g.DrawLine(&pen, cx + p.x1 * k, cy + p.y1 * k, cx + p.x2 * k, cy + p.y2 * k);
                else if (p.kind == Prim::Ring) g.DrawEllipse(&pen, cx - p.r * k, cy - p.r * k, p.r * 2 * k, p.r * 2 * k);
                else { float r = p.r * k + extra * 0.5f; g.FillEllipse(&br, cx - r, cy - r, r * 2, r * 2); }
            }
        }
    }
    POINT dst{ (area.left + area.right) / 2 - S / 2, (area.top + area.bottom) / 2 - S / 2 };
    POINT src{ 0, 0 }; SIZE sz{ S, S };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_wnd, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}

static void Thread() {
    ULONG_PTR tok; GdiplusStartupInput gsi; GdiplusStartup(&tok, &gsi, nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NoirCrosshair";
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            wc.lpszClassName, L"Noir Crosshair", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    bool visible = false;
    std::string lastKey;
    while (g_run) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        CrosshairCfg c;
        { std::lock_guard lk(config::Mutex()); c = config::Get().crosshair; }
        GameProfile prof;
        bool on = c.enabled;
        if (games::ActiveProfile(prof) && prof.crosshair >= 0) on = prof.crosshair == 1;

        HWND fg = GetForegroundWindow();
        DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
        HWND rbx = nullptr;
        for (auto& r : sysmon::Get().roblox) if (r.pid == pid) rbx = r.hwnd ? r.hwnd : fg;
        bool want = on && g_shown && rbx && !IsIconic(rbx);
        if (want) {
            RECT area; GetClientRect(rbx, &area);
            POINT tl{ area.left, area.top }, br{ area.right, area.bottom };
            ClientToScreen(rbx, &tl); ClientToScreen(rbx, &br);
            area = { tl.x, tl.y, br.x, br.y };
            float k = GetDpiForWindow(rbx) / 96.f;
            if (k <= 0) k = 1;
            char key[256];
            snprintf(key, sizeof key, "%ld,%ld,%ld,%ld,%d,%u,%.1f,%.1f,%.1f,%d,%d,%d,%.2f", area.left, area.top, area.right, area.bottom,
                     c.style, c.color, c.size, c.thickness, c.gap, c.outline, c.centerDot, c.opacity, k);
            if (!visible || lastKey != key) { Render(c, area, k); lastKey = key; visible = true; }
        } else if (visible) { ShowWindow(g_wnd, SW_HIDE); visible = false; lastKey.clear(); }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, visible ? 50 : 200, QS_ALLINPUT);
    }
    DestroyWindow(g_wnd); g_wnd = nullptr;
    GdiplusShutdown(tok);
}

void Start() { if (g_run) return; g_run = true; g_thread = std::thread(Thread); }
void Stop() { g_run = false; if (g_thread.joinable()) g_thread.join(); }
void Toggle() { g_shown = !g_shown; }
bool Shown() { return g_shown; }

}
