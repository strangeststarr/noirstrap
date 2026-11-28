#include "Overlay.h"
#include "SysMonitor.h"
#include "Config.h"
#include "Games.h"
#include "Util.h"
#include "Hotkeys.h"
#include "Speedrun.h"
#include "Lang.h"
#include <algorithm>
#include <cstdarg>
#include <vector>
#include <mutex>
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#include <thread>
#include <atomic>
#include <ctime>

using namespace Gdiplus;

namespace overlay {

static std::thread g_thread;
static std::atomic<bool> g_run{false};
static std::atomic<bool> g_shown{true};
static HWND g_wnd = nullptr;
static RECT g_lastArea{};          // where the last frame was placed (Roblox client area or monitor)
static bool g_locked = false;      // click-through: can't be grabbed
static bool g_dragging = false;
static POINT g_grab{};             // cursor offset inside the panel when the drag started

// Unlocked, the panel can be grabbed anywhere and dragged. It's moved by hand (mouse
// capture) rather than the system move loop, so it never activates and the game keeps
// focus. Double-click snaps back to the chosen corner.
static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCHITTEST: return g_locked ? HTTRANSPARENT : HTCLIENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_SIZEALL)); return TRUE;
    case WM_LBUTTONDBLCLK: {
        { std::lock_guard lk(config::Mutex()); config::Get().overlayFx = config::Get().overlayFy = -1; }
        config::Save();
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT p; GetCursorPos(&p);
        RECT w; GetWindowRect(h, &w);
        g_grab = { p.x - w.left, p.y - w.top };
        g_dragging = true;
        SetCapture(h);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (g_dragging) {
            POINT p; GetCursorPos(&p);
            SetWindowPos(h, nullptr, p.x - g_grab.x, p.y - g_grab.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (!g_dragging) return 0;
        [[fallthrough]];
    case WM_LBUTTONUP: {
        if (!g_dragging) return 0;
        g_dragging = false;
        if (GetCapture() == h) ReleaseCapture();
        RECT w; GetWindowRect(h, &w);
        RECT a = g_lastArea;
        int fw = (a.right - a.left) - (w.right - w.left), fh = (a.bottom - a.top) - (w.bottom - w.top);
        {
            std::lock_guard lk(config::Mutex());
            config::Get().overlayFx = fw > 0 ? std::clamp((float)(w.left - a.left) / fw, 0.f, 1.f) : 0.f;
            config::Get().overlayFy = fh > 0 ? std::clamp((float)(w.top - a.top) / fh, 0.f, 1.f) : 0.f;
        }
        config::Save();
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_MAXIMIZE || (wp & 0xfff0) == SC_KEYMENU) return 0;
        break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void RoundRect(GraphicsPath& p, REAL x, REAL y, REAL w, REAL h, REAL r) {
    REAL d = r * 2;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}

static std::wstring Fmt(const wchar_t* f, ...) {
    wchar_t b[128]; va_list ap; va_start(ap, f); _vsnwprintf_s(b, _TRUNCATE, f, ap); va_end(ap); return b;
}

struct Row { std::wstring label, value, extra; float bar; };

static void Render(const sysmon::Snapshot& s, const Config& c, HWND target) {
    const float k = std::clamp(c.overlayScale, 0.6f, 2.0f);
    std::vector<Row> rows;
    if (c.ovCpu) {
        std::wstring ex;
        if (c.ovTemps && s.cpuTempC > 0) ex = Fmt(L"%.0f°C", s.cpuTempC);
        if (s.cpuMHz > 0) ex += (ex.empty() ? L"" : L"  ") + Fmt(L"%.1f GHz", s.cpuMHz / 1000.0);
        rows.push_back({ L"CPU", Fmt(L"%.0f%%", s.cpuPct), ex, (float)s.cpuPct / 100.f });
    }
    if (c.ovGpu) {
        std::wstring ex;
        if (c.ovTemps && s.gpuTempC > 0) ex = Fmt(L"%.0f°C", s.gpuTempC);
        if (s.gpuPowerW > 0) ex += (ex.empty() ? L"" : L"  ") + Fmt(L"%.0f W", s.gpuPowerW);
        rows.push_back({ L"GPU", Fmt(L"%.0f%%", s.gpuPct), ex, (float)s.gpuPct / 100.f });
    }
    if (c.ovRam) rows.push_back({ L"RAM", Fmt(L"%.1f", s.ramUsedGB), Fmt(L"/ %.0f GB", s.ramTotalGB),
                                  s.ramTotalGB > 0 ? (float)(s.ramUsedGB / s.ramTotalGB) : 0.f });
    if (c.ovVram && s.vramTotalGB > 0) rows.push_back({ L"VRAM", Fmt(L"%.1f", s.vramUsedGB), Fmt(L"/ %.0f GB", s.vramTotalGB),
                                                        (float)(s.vramUsedGB / s.vramTotalGB) });
    if (c.ovRoblox) {
        std::wstring ex = s.roblox.empty() ? L"not running" : Fmt(L"%d inst  ·  %.1f GB", (int)s.roblox.size(), s.robloxRamMB / 1024.0);
        double rcpu = 0; for (auto& r : s.roblox) rcpu += r.cpuPct;
        rows.push_back({ L"RBX", s.roblox.empty() ? L"—" : Fmt(L"%.0f%%", rcpu), ex, -1.f });
    }

    const int W = (int)(236 * k);
    const float pad = 12 * k, rowH = 22 * k, headH = 22 * k, graphH = c.ovGraph ? 36 * k : 0;
    const int H = (int)(pad * 2 + headH + rows.size() * rowH + (graphH ? graphH + 6 * k : 0));

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, dib);
    {
        Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.Clear(Color(0, 0, 0, 0));

        BYTE a = (BYTE)std::clamp(c.overlayOpacity * 255 / 100, 40, 255);
        GraphicsPath bg; RoundRect(bg, 0.5f, 0.5f, W - 1.f, H - 1.f, 10 * k);
        SolidBrush bgb(Color(a, 8, 8, 8)); g.FillPath(&bgb, &bg);
        Pen border(Color(std::min<int>(a, 70), 255, 255, 255), 1.f); g.DrawPath(&border, &bg);

        FontFamily ff(L"Segoe UI");
        Font fHead(&ff, 9.5f * k, FontStyleBold, UnitPixel);
        Font fLab(&ff, 11.f * k, FontStyleBold, UnitPixel);
        Font fVal(&ff, 13.f * k, FontStyleBold, UnitPixel);
        Font fEx(&ff, 11.f * k, FontStyleRegular, UnitPixel);
        SolidBrush white(Color(255, 245, 245, 245)), dim(Color(255, 140, 140, 140)), faint(Color(255, 60, 60, 60));

        float y = pad;
        g.DrawString(L"N O I R", -1, &fHead, PointF(pad, y), &white);
        // Key reminder, top right, so nobody forgets how to hide it
        Font fHint(&ff, 10.f * k, FontStyleBold, UnitPixel);
        std::string hs = lang::T("%s to hide"); hs.replace(hs.find("%s"), 2, hotkeys::KeyName(c.overlayKey));
        std::wstring hint = util::Widen(hs);
        RectF hb; g.MeasureString(hint.c_str(), -1, &fHint, PointF(0, 0), &hb);
        float hx = W - pad - hb.Width;
        SolidBrush hintBrush(Color(255, 160, 160, 160));
        g.DrawString(hint.c_str(), -1, &fHint, PointF(hx, y), &hintBrush);
        if (c.ovClock) {
            time_t t = time(nullptr); tm lt; localtime_s(&lt, &t);
            std::wstring clk = Fmt(L"%02d:%02d", lt.tm_hour, lt.tm_min);
            RectF bb; g.MeasureString(clk.c_str(), -1, &fHead, PointF(0, 0), &bb);
            g.DrawString(clk.c_str(), -1, &fHead, PointF(hx - 8 * k - bb.Width, y), &dim);
        }
        y += headH;

        for (auto& r : rows) {
            g.DrawString(r.label.c_str(), -1, &fLab, PointF(pad, y + 2 * k), &dim);
            g.DrawString(r.value.c_str(), -1, &fVal, PointF(pad + 40 * k, y), &white);
            RectF vb; g.MeasureString(r.value.c_str(), -1, &fVal, PointF(0, 0), &vb);
            g.DrawString(r.extra.c_str(), -1, &fEx, PointF(pad + 40 * k + vb.Width + 2 * k, y + 2 * k), &dim);
            if (r.bar >= 0) {
                float bx = W - pad - 46 * k, by = y + rowH * 0.45f, bw = 46 * k, bh = 3 * k;
                g.FillRectangle(&faint, bx, by, bw, bh);
                g.FillRectangle(&white, bx, by, bw * std::clamp(r.bar, 0.f, 1.f), bh);
            }
            y += rowH;
        }

        if (graphH > 0) {
            y += 4 * k;
            float gx = pad, gw = W - pad * 2;
            Pen grid(Color(40, 255, 255, 255), 1.f);
            g.DrawLine(&grid, gx, y + graphH, gx + gw, y + graphH);
            auto plot = [&](const std::array<float, sysmon::kHistory>& h, const Color& col, float wpx) {
                std::vector<PointF> pts;
                for (int i = 0; i < sysmon::kHistory; ++i)
                    pts.emplace_back(gx + gw * i / (sysmon::kHistory - 1), y + graphH - graphH * std::clamp(h[i], 0.f, 100.f) / 100.f);
                Pen p(col, wpx);
                g.DrawLines(&p, pts.data(), (INT)pts.size());
            };
            if (c.ovGpu) plot(s.gpuHist, Color(170, 140, 140, 140), 1.2f * k);
            if (c.ovCpu) plot(s.cpuHist, Color(230, 255, 255, 255), 1.4f * k);
        }
    }

    // Placement: corner of the Roblox window if it's in front, otherwise the monitor
    RECT area{};
    if (target) {
        GetClientRect(target, &area);
        POINT tl{ area.left, area.top }, br{ area.right, area.bottom };
        ClientToScreen(target, &tl); ClientToScreen(target, &br);
        area = { tl.x, tl.y, br.x, br.y };
    } else {
        MONITORINFO mi{ sizeof mi };
        GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &mi);
        area = mi.rcWork;
    }
    int m = (int)(14 * k);
    int x = (c.overlayCorner == 1 || c.overlayCorner == 3) ? area.right - W - m : area.left + m;
    int yPos = (c.overlayCorner >= 2) ? area.bottom - H - m : area.top + m + (c.overlayCorner < 2 && target ? (int)(36 * k) : 0)
               + (c.overlayCorner == 0 && target ? speedrun::VisibleHeight() : 0);   // stack under the speedrun timer
    if (c.overlayFx >= 0 && c.overlayFy >= 0) {   // dragged somewhere: same relative spot in the window
        x = area.left + (int)(c.overlayFx * std::max<LONG>(0, (area.right - area.left) - W));
        yPos = area.top + (int)(c.overlayFy * std::max<LONG>(0, (area.bottom - area.top) - H));
    }
    g_lastArea = area;

    POINT src{ 0, 0 }, dst{ x, yPos };
    SIZE sz{ W, H };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_wnd, screen, g_dragging ? nullptr : &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);

    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

static void Thread() {
    ULONG_PTR gdipTok; GdiplusStartupInput gsi; GdiplusStartup(&gdipTok, &gsi, nullptr);
    WNDCLASSW wc{}; wc.style = CS_DBLCLKS; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NoirOverlay";
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            wc.lpszClassName, L"Noir Overlay", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    bool visible = false;
    while (g_run) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }

        Config c;
        { std::lock_guard lk(config::Mutex()); c = config::Get(); }
        sysmon::Snapshot s = sysmon::Get();

        HWND fg = GetForegroundWindow();
        DWORD fgPid = 0; GetWindowThreadProcessId(fg, &fgPid);
        HWND robloxWnd = nullptr;
        for (auto& r : s.roblox) if (r.pid == fgPid) robloxWnd = r.hwnd ? r.hwnd : fg;

        if (c.overlayLocked != g_locked) {
            g_locked = c.overlayLocked;
            LONG_PTR ex = GetWindowLongPtrW(g_wnd, GWL_EXSTYLE);
            SetWindowLongPtrW(g_wnd, GWL_EXSTYLE, g_locked ? (ex | WS_EX_TRANSPARENT) : (ex & ~WS_EX_TRANSPARENT));
        }

        GameProfile prof;
        if (games::ActiveProfile(prof) && prof.overlay >= 0 && robloxWnd) c.overlay = prof.overlay == 1;   // this game's own setting
        bool want = c.overlay && g_shown && (!c.overlayOnlyRoblox || robloxWnd);
        if (want && robloxWnd && IsIconic(robloxWnd)) want = false;
        // mouse messages wake this loop too; don't redraw more than ~4x a second for them
        static uint64_t lastDraw = 0;
        uint64_t nowT = GetTickCount64();
        if (want) {
            if (!visible || nowT - lastDraw >= 240) { Render(s, c, robloxWnd); visible = true; lastDraw = nowT; }
        }
        else if (visible) { ShowWindow(g_wnd, SW_HIDE); visible = false; }

        MsgWaitForMultipleObjects(0, nullptr, FALSE, 500, QS_ALLINPUT);
    }
    DestroyWindow(g_wnd); g_wnd = nullptr;
    GdiplusShutdown(gdipTok);
}

void Start() { g_run = true; g_thread = std::thread(Thread); }
void Stop() { g_run = false; if (g_thread.joinable()) g_thread.join(); }
void Toggle() { g_shown = !g_shown; }
bool Shown() { return g_shown; }

}
