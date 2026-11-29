#include "Speedrun.h"
#include "Config.h"
#include "SysMonitor.h"
#include "Lang.h"
#include "Util.h"
#include <algorithm>
#include <thread>
#include <atomic>
#include <mutex>
#include <cmath>
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>

using namespace Gdiplus;

namespace speedrun {

static std::thread g_thread;
static std::atomic<bool> g_run{false};
static std::atomic<bool> g_shown{false};
static std::atomic<int> g_height{0};
static HWND g_wnd = nullptr;
static HANDLE g_wake = nullptr;

static std::mutex g_mx;
static long long g_acc = 0;        // QPC ticks banked by earlier runs / before the last pause
static long long g_since = 0;      // QPC at the last start (running only)
static bool g_running = false;
static uint64_t g_doneAt = 0;      // countdown: GetTickCount64() when it hit 0 (0 = not done)

static long long Qpc() { LARGE_INTEGER v; QueryPerformanceCounter(&v); return v.QuadPart; }
static long long Freq() { static long long f = [] { LARGE_INTEGER v; QueryPerformanceFrequency(&v); return v.QuadPart; }(); return f; }
static void Wake() { if (g_wake) SetEvent(g_wake); }

void ToggleShown() { g_shown = !g_shown; Wake(); }
bool Shown() { return g_shown; }

void StartPause() {
    {
        std::lock_guard lk(g_mx);
        if (g_running) { g_acc += Qpc() - g_since; g_running = false; }
        else { g_since = Qpc(); g_running = true; }
    }
    g_shown = true;
    Wake();
}

void Cycle() {
    bool paused;
    { std::lock_guard lk(g_mx); paused = !g_running && g_acc > 0; }
    if (paused) Reset(); else StartPause();
}

void Reset() {
    { std::lock_guard lk(g_mx); g_acc = 0; g_running = false; g_doneAt = 0; }
    Wake();
}

bool Running() { std::lock_guard lk(g_mx); return g_running; }
bool Done() { std::lock_guard lk(g_mx); return g_doneAt != 0; }

static double Length(const SpeedrunCfg& c) { return std::clamp(c.minutes, 1, 600) * 60.0; }

void Display(const SpeedrunCfg& c, double elapsed, std::string& big, std::string& tail) {
    if (c.mode == 1) {   // countdown: whole seconds, rounded up so it starts on 40:00 and ends on 0:00
        big = Format(std::ceil(std::max(0.0, Length(c) - elapsed) - 1e-6), false);
        tail.clear();
        return;
    }
    std::string full = Format(elapsed);
    size_t dot = full.rfind('.');
    big = full.substr(0, dot); tail = full.substr(dot);
}

// Countdown reached 0: stop on 0:00, pop the panel back up if it was hidden, chime.
static void CheckDone(const SpeedrunCfg& c) {
    if (c.mode != 1) return;
    {
        std::lock_guard lk(g_mx);
        if (!g_running) return;
        long long len = (long long)(Length(c) * Freq());
        if (g_acc + (Qpc() - g_since) < len) return;
        g_acc = len; g_running = false; g_doneAt = GetTickCount64();
    }
    util::Log("timer: countdown finished");
    if (c.popUp) g_shown = true;
    if (c.sound) MessageBeep(MB_ICONASTERISK);
}

double Seconds() {
    std::lock_guard lk(g_mx);
    long long t = g_acc + (g_running ? Qpc() - g_since : 0);
    return (double)t / Freq();
}

std::string Format(double sec, bool ms) {
    long long total = (long long)std::floor(std::max(0.0, sec) * 1000.0);
    int milli = (int)(total % 1000); long long s = total / 1000;
    int h = (int)(s / 3600), m = (int)(s / 60 % 60), x = (int)(s % 60);
    char b[48];
    if (h) snprintf(b, sizeof b, ms ? "%d:%02d:%02d.%03d" : "%d:%02d:%02d", h, m, x, milli);
    else   snprintf(b, sizeof b, ms ? "%d:%02d.%03d" : "%d:%02d", m, x, milli);
    return b;
}

int VisibleHeight() { return g_height; }

const char* ShowKeyName(int i)  { switch (i) { case 1: return "Alt + Y"; case 2: return "Ctrl + Shift + T"; } return "Alt + T"; }
const char* RunKeyName(int i) { switch (i) { case 1: return "F4"; case 2: return "F5"; case 3: return "Home"; case 4: return "Alt + S"; } return "F1"; }

static void RoundRect(GraphicsPath& p, REAL x, REAL y, REAL w, REAL h, REAL r) {
    REAL d = r * 2;
    p.AddArc(x, y, d, d, 180, 90); p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90); p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}

static void Render(const SpeedrunCfg& c, const RECT& area, float k, double sec, bool running, const wchar_t* savePng = nullptr) {
    std::string bigS, smallS;
    Display(c, sec, bigS, smallS);
    std::wstring big = util::Widen(bigS), msTxt = util::Widen(smallS);
    const bool countdown = c.mode == 1;
    uint64_t doneAt; { std::lock_guard lk(g_mx); doneAt = g_doneAt; }
    const bool done = countdown && doneAt;
    // first 10 s after it ends: the panel pulses
    const float flash = done && GetTickCount64() - doneAt < 10000 ? 0.5f + 0.5f * std::cos((float)((GetTickCount64() - doneAt) % 900) / 900.f * 6.2832f) : 0.f;
    const bool started = running || sec > 0;
    const bool hint = c.hints && !running;

    HDC screen = GetDC(nullptr);
    FontFamily ff(L"Segoe UI");
    Font fBig(&ff, 40.f * k, FontStyleBold, UnitPixel), fSmall(&ff, 24.f * k, FontStyleBold, UnitPixel);
    Font fHead(&ff, 10.f * k, FontStyleBold, UnitPixel), fHint(&ff, 10.5f * k, FontStyleBold, UnitPixel);
    StringFormat sf(StringFormat::GenericTypographic()); sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    RectF bb, sb;
    {
        Graphics mg(screen);
        mg.MeasureString(big.c_str(), -1, &fBig, PointF(0, 0), &sf, &bb);
        if (!msTxt.empty()) mg.MeasureString(msTxt.c_str(), -1, &fSmall, PointF(0, 0), &sf, &sb);
    }
    std::wstring hintTxt;
    if (hint) {
        std::string h = std::string(RunKeyName(c.runKey)) + "  " + lang::T(started ? "reset" : "start");
        hintTxt = util::Widen(h);
    }
    RectF hbx{};
    if (hint) { Graphics mg(screen); mg.MeasureString(hintTxt.c_str(), -1, &fHint, PointF(0, 0), &sf, &hbx); }

    const float pad = 14 * k, headH = 16 * k, digitsH = 44 * k, hintH = hint ? 22 * k : 0;
    // width grows with the time (minutes -> hours) but never shrinks while you look at it
    static int s_minW = 0;
    int W = (int)std::ceil(std::max({ 196.f * k, pad * 2 + bb.Width + sb.Width + 4 * k, pad * 2 + hbx.Width }));
    if (sec <= 0 && !running) s_minW = 0;
    W = std::max(W, s_minW); s_minW = W;
    const int H = (int)std::ceil(pad * 2 + headH + digitsH + hintH);

    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, dib);
    {
        Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.Clear(Color(0, 0, 0, 0));
        BYTE a = (BYTE)std::clamp(c.opacity * 255 / 100, 40, 255);
        GraphicsPath bg; RoundRect(bg, 0.5f, 0.5f, W - 1.f, H - 1.f, 12 * k);
        SolidBrush bgb(Color(a, (BYTE)(6 + 40 * flash), (BYTE)(6 + 40 * flash), (BYTE)(6 + 40 * flash))); g.FillPath(&bgb, &bg);
        Pen border(Color(done ? (BYTE)(120 + 135 * flash) : (BYTE)std::min<int>(a, running ? 110 : 60), 255, 255, 255), done ? 1.5f * k : 1.f); g.DrawPath(&border, &bg);

        SolidBrush white(Color(255, 250, 250, 250)), dim(Color(255, 150, 150, 150)), faint(Color(255, 95, 95, 95));
        float y = pad;
        g.DrawString(countdown ? L"T I M E R" : L"S P E E D R U N", -1, &fHead, PointF(pad, y), &sf, &dim);
        // state, top right: a white dot that breathes while running
        std::wstring st = util::Widen(lang::T(done ? "TIME'S UP" : running ? "LIVE" : started ? "PAUSED" : "READY"));
        RectF stb; g.MeasureString(st.c_str(), -1, &fHead, PointF(0, 0), &sf, &stb);
        float sx = W - pad - stb.Width;
        g.DrawString(st.c_str(), -1, &fHead, PointF(sx, y), &sf, running || done ? &white : &dim);
        if (running) {
            float ph = 0.5f + 0.5f * std::sin((float)(GetTickCount64() % 1200) / 1200.f * 6.2832f);
            SolidBrush dotb(Color((BYTE)(120 + 135 * ph), 255, 255, 255));
            float r = 3.2f * k; g.FillEllipse(&dotb, sx - 8 * k - r, y + 6 * k - r, r * 2, r * 2);
        }
        y += headH;
        SolidBrush& digits = started || countdown ? white : dim;
        g.DrawString(big.c_str(), -1, &fBig, PointF(pad, y - 2 * k), &sf, &digits);
        // milliseconds sit on the same baseline, a size down
        float base = y - 2 * k + fBig.GetHeight(&g) * 0.80f;
        if (!msTxt.empty())
            g.DrawString(msTxt.c_str(), -1, &fSmall, PointF(pad + bb.Width + 2 * k, base - fSmall.GetHeight(&g) * 0.80f), &sf, running ? &white : &dim);
        y += digitsH;
        if (hint) g.DrawString(hintTxt.c_str(), -1, &fHint, PointF(pad, y + 4 * k), &sf, &faint);
        if (savePng) {   // test hook: the panel over a mid-grey "game"
            Bitmap out(W + 40, H + 40, PixelFormat32bppARGB);
            Graphics og(&out); og.Clear(Color(255, 70, 90, 110)); og.DrawImage(&bmp, 20, 20, W, H);
            CLSID png{ 0x557cf406, 0x1a04, 0x11d3, { 0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e } };
            out.Save(savePng, &png, nullptr);
        }
    }
    if (savePng) { SelectObject(mem, old); DeleteObject(dib); DeleteDC(mem); ReleaseDC(nullptr, screen); return; }
    int m = (int)(14 * k);
    POINT dst{ area.left + m, area.top + m + (int)(36 * k) };
    POINT src{ 0, 0 }; SIZE sz{ W, H };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_wnd, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    g_height = H + (int)(10 * k);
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
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NoirSpeedrun";
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            wc.lpszClassName, L"Noir Speedrun", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    bool visible = false;
    std::string lastKey;
    while (g_run) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        SpeedrunCfg c;
        { std::lock_guard lk(config::Mutex()); c = config::Get().speedrun; }
        HWND fg = GetForegroundWindow();
        DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
        HWND rbx = nullptr;
        for (auto& r : sysmon::Get().roblox) if (r.pid == pid) rbx = r.hwnd ? r.hwnd : fg;
        if (c.enabled) CheckDone(c);
        bool want = c.enabled && g_shown && rbx && !IsIconic(rbx);
        bool running = Running();
        uint64_t doneAt; { std::lock_guard lk(g_mx); doneAt = g_doneAt; }
        bool flashing = c.mode == 1 && doneAt && GetTickCount64() - doneAt < 10500;
        if (want) {
            RECT area; GetClientRect(rbx, &area);
            POINT tl{ area.left, area.top }, br{ area.right, area.bottom };
            ClientToScreen(rbx, &tl); ClientToScreen(rbx, &br);
            area = { tl.x, tl.y, br.x, br.y };
            float k = GetDpiForWindow(rbx) / 96.f;
            if (k <= 0) k = 1;
            k *= std::clamp(c.scale, 0.6f, 2.f);
            double sec = Seconds();
            std::string big, tail; Display(c, sec, big, tail);
            char key[200];
            snprintf(key, sizeof key, "%ld,%ld,%.3f,%d,%d,%d,%d,%d,%s%s,%d", area.left, area.top, k, c.opacity, c.runKey, c.hints, c.mode, running, big.c_str(), tail.c_str(), doneAt != 0);
            if (flashing || !visible || lastKey != key) { Render(c, area, k, sec, running); lastKey = key; visible = true; }
        } else if (visible) { ShowWindow(g_wnd, SW_HIDE); visible = false; lastKey.clear(); g_height = 0; }
        HANDLE hs[1] = { g_wake };
        // ~60 fps while the stopwatch runs so the milliseconds roll, or while the finished countdown
        // pulses; a countdown only changes once a second
        DWORD wait = visible && (flashing || (running && c.mode == 0)) ? 15 : running ? 50 : 150;
        MsgWaitForMultipleObjects(1, hs, FALSE, wait, QS_ALLINPUT);
    }
    DestroyWindow(g_wnd); g_wnd = nullptr;
    GdiplusShutdown(tok);
}

void TestShot(const wchar_t* path, double sec, bool running, int runKey, int mode) {
    ULONG_PTR tok; GdiplusStartupInput gsi; GdiplusStartup(&tok, &gsi, nullptr);
    SpeedrunCfg c; c.runKey = runKey; c.mode = mode;
    if (mode == 1 && sec >= Length(c)) g_doneAt = GetTickCount64() - 1;   // brightest point of the pulse
    Render(c, RECT{}, 1.f, sec, running, path);
    GdiplusShutdown(tok);
}

void Start() {
    if (g_run) return;
    if (!g_wake) g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_run = true; g_thread = std::thread(Thread);
}
void Stop() { g_run = false; Wake(); if (g_thread.joinable()) g_thread.join(); }

}
