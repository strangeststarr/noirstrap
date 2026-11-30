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
#include <vector>
#include <windowsx.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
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

// ------------------------------------------------------------------ alarm
// Made here instead of a Windows sound so it can't be mistaken for a notification:
// a soft three-note chime (like a bell, rising), a pause, looped until the timer is stopped.
static std::vector<uint8_t> g_wav;
static std::atomic<bool> g_ringing{false};
static void BuildAlarm() {
    if (!g_wav.empty()) return;
    const int rate = 22050;
    std::vector<int16_t> s;
    // a bell note: quick soft attack, then it rings out. Sine plus a quiet octave, nothing sharp.
    auto tone = [&](double hz, double sec) {
        int n = (int)(rate * sec);
        for (int i = 0; i < n; ++i) {
            double t = (double)i / rate;
            double env = std::min(1.0, t / 0.012) * std::exp(-t * 5.0) * std::min(1.0, (n - i) / 200.0);
            double v = 0.8 * std::sin(6.2831853 * hz * t) + 0.2 * std::sin(6.2831853 * hz * 2 * t);
            s.push_back((int16_t)(v * env * 0.32 * 32767));
        }
    };
    auto gap = [&](double sec) { s.insert(s.end(), (size_t)(rate * sec), 0); };
    tone(784, 0.32); tone(988, 0.32); tone(1175, 0.7);   // G5 B5 D6
    gap(0.8);
    uint32_t data = (uint32_t)(s.size() * 2);
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) g_wav.push_back((uint8_t)(v >> (8 * i))); };
    auto u16 = [&](uint16_t v) { g_wav.push_back((uint8_t)v); g_wav.push_back((uint8_t)(v >> 8)); };
    auto tag = [&](const char* t) { g_wav.insert(g_wav.end(), t, t + 4); };
    tag("RIFF"); u32(36 + data); tag("WAVE");
    tag("fmt "); u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    tag("data"); u32(data);
    const uint8_t* p = (const uint8_t*)s.data(); g_wav.insert(g_wav.end(), p, p + data);
}
static void Ring() {
    BuildAlarm();
    if (!g_ringing.exchange(true)) PlaySoundW((LPCWSTR)g_wav.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_LOOP | SND_NODEFAULT);
}
static void Silence() { if (g_ringing.exchange(false)) PlaySoundW(nullptr, nullptr, 0); }
static bool Blink(uint64_t doneAt) { return (GetTickCount64() - doneAt) % 660 < 360; }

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
    Silence();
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

// Countdown reached 0: stop on 0:00, bring the panel back, ring until it is stopped (F1, a click, Reset).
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
    g_shown = true;   // always comes back on screen: you are meant to notice
    if (c.sound) Ring();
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

// ------------------------------------------------------------------ clicks on the panel
// The panel takes clicks (without taking focus from Roblox): the title swaps stopwatch / timer,
// SET opens a tray with a slider and quick lengths for the countdown.
enum Hit { kNone = 0, kLabel, kSet, kTrack, kDone, kChip0 = 10 };
static const int kChipMin[] = { 5, 10, 15, 30, 40, 60 };
struct HitRect { int id; RectF r; };
static std::vector<HitRect> g_hits;     // filled by Render, read by WndProc (same thread)
static RectF g_track;                   // slider track, window coords
static int g_hover = kNone;
static bool g_tray = false, g_drag = false, g_tracking = false;

static int HitAt(float x, float y) {
    for (auto& h : g_hits) if (h.r.Contains(x, y)) return h.id;
    return kNone;
}

static void SetMinutes(int m, bool save) {
    {
        std::lock_guard lk(config::Mutex());
        config::Get().speedrun.minutes = std::clamp(m, 1, 180);
    }
    if (!Running()) Reset();   // an idle countdown shows the new length straight away
    if (save) config::Save();
    Wake();
}

static void SliderTo(float x) {
    if (g_track.Width <= 0) return;
    float t = std::clamp((x - g_track.X) / g_track.Width, 0.f, 1.f);
    SetMinutes(1 + (int)std::lround(t * 179), false);
}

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
    // until it's stopped the panel flashes: solid white with black text, then back, about 1.5x a second
    const bool inv = done && Blink(doneAt);
    const bool started = running || sec > 0;
    const bool tray = countdown && g_tray;
    const bool hint = done || (c.hints && !running && !tray);
    g_hits.clear();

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
    if (done) hintTxt = util::Widen(std::string(RunKeyName(c.runKey)) + "  " + lang::T("or click to stop"));
    else if (hint) {
        std::string h = std::string(RunKeyName(c.runKey)) + "  " + lang::T(started ? "reset" : "start");
        hintTxt = util::Widen(h);
    }
    RectF hbx{};
    if (hint) { Graphics mg(screen); mg.MeasureString(hintTxt.c_str(), -1, &fHint, PointF(0, 0), &sf, &hbx); }

    const float pad = 14 * k, headH = 16 * k, digitsH = 44 * k, hintH = hint ? 22 * k : 0, trayH = tray ? 62 * k : 0;
    // width grows with the time (minutes -> hours) but never shrinks while you look at it
    static int s_minW = 0;
    int W = (int)std::ceil(std::max({ (tray ? 262.f : 196.f) * k, pad * 2 + bb.Width + sb.Width + 4 * k, pad * 2 + hbx.Width }));
    if (sec <= 0 && !running) s_minW = 0;
    W = std::max(W, s_minW); s_minW = W;
    const int H = (int)std::ceil(pad * 2 + headH + digitsH + hintH + trayH);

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
        SolidBrush bgb(inv ? Color(255, 250, 250, 250) : Color(done ? 255 : a, 6, 6, 6)); g.FillPath(&bgb, &bg);
        Pen border(Color(done ? 255 : (BYTE)std::min<int>(a, running ? 110 : 60), 255, 255, 255), done ? 2.5f * k : 1.f); g.DrawPath(&border, &bg);

        SolidBrush white(inv ? Color(255, 8, 8, 8) : Color(255, 250, 250, 250)), dim(inv ? Color(255, 60, 60, 60) : Color(255, 150, 150, 150)),
                   faint(inv ? Color(255, 40, 40, 40) : done ? Color(255, 200, 200, 200) : Color(255, 95, 95, 95));
        float y = pad;
        // title: click to swap stopwatch <-> timer
        const wchar_t* title = countdown ? L"T I M E R" : L"S T O P W A T C H";
        RectF tb; g.MeasureString(title, -1, &fHead, PointF(0, 0), &sf, &tb);
        bool hl = g_hover == kLabel;
        g.DrawString(title, -1, &fHead, PointF(pad, y), &sf, hl ? &white : &dim);
        // a small swap mark after it
        {
            float ax = pad + tb.Width + 5 * k, ay = y + 6 * k;
            Pen sw(hl ? Color(255, 250, 250, 250) : Color(255, 110, 110, 110), 1.2f * k);
            g.DrawLine(&sw, ax, ay - 2 * k, ax + 7 * k, ay - 2 * k); g.DrawLine(&sw, ax + 5 * k, ay - 4 * k, ax + 7 * k, ay - 2 * k);
            g.DrawLine(&sw, ax, ay + 2 * k, ax + 7 * k, ay + 2 * k); g.DrawLine(&sw, ax, ay + 2 * k, ax + 2 * k, ay + 4 * k);
            g_hits.push_back({ kLabel, RectF(pad - 4 * k, y - 4 * k, tb.Width + 20 * k, headH + 4 * k) });
            // SET chip (timer only): opens the length tray
            if (countdown) {
                const wchar_t* set = tray ? L"DONE" : L"SET";
                RectF cb; g.MeasureString(set, -1, &fHead, PointF(0, 0), &sf, &cb);
                float cx = ax + 16 * k, cw = cb.Width + 12 * k, ch = 15 * k, cy = y - 2.5f * k;
                bool hs = g_hover == kSet || tray;
                GraphicsPath cp; RoundRect(cp, cx, cy, cw, ch, 5 * k);
                SolidBrush cf(Color(hs ? 255 : 0, 250, 250, 250)); if (hs) g.FillPath(&cf, &cp);
                Pen cpen(Color(150, 255, 255, 255), 1.f); if (!hs) g.DrawPath(&cpen, &cp);
                SolidBrush ctxt(hs ? Color(255, 10, 10, 10) : Color(255, 210, 210, 210));
                g.DrawString(set, -1, &fHead, PointF(cx + 6 * k, y), &sf, &ctxt);
                g_hits.push_back({ kSet, RectF(cx - 3 * k, cy - 3 * k, cw + 6 * k, ch + 6 * k) });
            }
        }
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
        if (tray) {
            // slider: 1..180 minutes
            float tx = pad + 6 * k, tw = W - pad * 2 - 12 * k, ty = y + 12 * k;
            g_track = RectF(tx, ty - 3 * k, tw, 6 * k);
            float t = (std::clamp(c.minutes, 1, 180) - 1) / 179.f;
            SolidBrush rail(Color(60, 255, 255, 255)), fill(Color(255, 250, 250, 250));
            GraphicsPath rp; RoundRect(rp, tx, ty - 2 * k, tw, 4 * k, 2 * k); g.FillPath(&rail, &rp);
            if (t > 0.01f) { GraphicsPath fp; RoundRect(fp, tx, ty - 2 * k, std::max(4 * k, tw * t), 4 * k, 2 * k); g.FillPath(&fill, &fp); }
            float kr = (g_drag || g_hover == kTrack ? 8.f : 7.f) * k;
            g.FillEllipse(&fill, tx + tw * t - kr, ty - kr, kr * 2, kr * 2);
            g_hits.push_back({ kTrack, RectF(tx - 10 * k, ty - 12 * k, tw + 20 * k, 24 * k) });
            // quick lengths
            float cy = y + 30 * k, cx = pad, ch = 20 * k, gap = 5 * k;
            float cw = (W - pad * 2 - gap * 5) / 6.f;
            for (int i = 0; i < 6; ++i) {
                bool on = c.minutes == kChipMin[i], hv = g_hover == kChip0 + i;
                GraphicsPath cp; RoundRect(cp, cx, cy, cw, ch, 6 * k);
                SolidBrush cf(on ? Color(255, 250, 250, 250) : Color(hv ? 50 : 22, 255, 255, 255)); g.FillPath(&cf, &cp);
                std::wstring l = std::to_wstring(kChipMin[i]);
                RectF lb; g.MeasureString(l.c_str(), -1, &fHint, PointF(0, 0), &sf, &lb);
                SolidBrush lt(on ? Color(255, 10, 10, 10) : Color(255, 220, 220, 220));
                g.DrawString(l.c_str(), -1, &fHint, PointF(cx + (cw - lb.Width) / 2, cy + (ch - lb.Height) / 2), &sf, &lt);
                g_hits.push_back({ kChip0 + i, RectF(cx, cy, cw, ch) });
                cx += cw + gap;
            }
        }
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
    switch (m) {
    case WM_NCHITTEST: return HTCLIENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;   // clicks land here, Roblox keeps focus
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, g_hover != kNone ? IDC_HAND : IDC_ARROW));
        return TRUE;
    case WM_MOUSEMOVE: {
        float x = (float)GET_X_LPARAM(l), y = (float)GET_Y_LPARAM(l);
        if (!g_tracking) { TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); g_tracking = true; }
        if (g_drag) SliderTo(x);
        int hv = g_drag ? kTrack : HitAt(x, y);
        if (hv != g_hover) { g_hover = hv; Wake(); }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_tracking = false;
        if (!g_drag && g_hover != kNone) { g_hover = kNone; Wake(); }
        return 0;
    case WM_LBUTTONDOWN: {
        float x = (float)GET_X_LPARAM(l), y = (float)GET_Y_LPARAM(l);
        if (Done()) { Reset(); return 0; }   // time's up: any click on the panel stops the alarm
        int id = HitAt(x, y);
        if (id == kLabel) {
            {
                std::lock_guard lk(config::Mutex());
                auto& sc = config::Get().speedrun;
                sc.mode = sc.mode == 1 ? 0 : 1;
            }
            g_tray = false;
            Reset();
            config::Save();
        } else if (id == kSet) {
            g_tray = !g_tray;
        } else if (id == kTrack) {
            g_drag = true; SetCapture(h); SliderTo(x);
        } else if (id >= kChip0 && id < kChip0 + 6) {
            SetMinutes(kChipMin[id - kChip0], true);
        }
        Wake();
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_drag) { g_drag = false; ReleaseCapture(); config::Save(); Wake(); }
        return 0;
    case WM_CAPTURECHANGED:
        if (g_drag) { g_drag = false; config::Save(); Wake(); }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// Time's up: a thick white frame blinks around the edges of the Roblox window, in step with the panel.
// Four thin click-through strips, so the game itself stays playable and untouched.
static HWND g_edge[4] = {};
static LRESULT CALLBACK EdgeProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}
static void ShowEdges(const RECT* area, float dpi, bool on) {
    for (int i = 0; i < 4; ++i) {
        if (!g_edge[i]) continue;
        if (!area) { ShowWindow(g_edge[i], SW_HIDE); continue; }
        int t = std::max(4, (int)(7 * dpi)), x = area->left, y = area->top, w = area->right - x, hgt = area->bottom - y;
        RECT r = i == 0 ? RECT{ x, y, x + w, y + t } : i == 1 ? RECT{ x, y + hgt - t, x + w, y + hgt }
               : i == 2 ? RECT{ x, y, x + t, y + hgt } : RECT{ x + w - t, y, x + w, y + hgt };
        SetLayeredWindowAttributes(g_edge[i], 0, on ? 255 : 0, LWA_ALPHA);
        SetWindowPos(g_edge[i], HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

static void Thread() {
    ULONG_PTR tok; GdiplusStartupInput gsi; GdiplusStartup(&tok, &gsi, nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NoirSpeedrun";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    WNDCLASSW ec{}; ec.lpfnWndProc = EdgeProc; ec.hInstance = wc.hInstance; ec.lpszClassName = L"NoirTimerEdge";
    ec.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    RegisterClassW(&ec);
    g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            wc.lpszClassName, L"Noir Stopwatch", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    for (auto& e : g_edge)
        e = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            ec.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    bool visible = false, edges = false;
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
        if ((!c.enabled || c.mode != 1) && Done()) Reset();   // turned off or switched to the stopwatch: alarm off
        bool want = c.enabled && g_shown && rbx && !IsIconic(rbx);
        bool running = Running();
        uint64_t doneAt; { std::lock_guard lk(g_mx); doneAt = g_doneAt; }
        bool alarm = c.mode == 1 && doneAt != 0;
        if (want) {
            RECT area; GetClientRect(rbx, &area);
            POINT tl{ area.left, area.top }, br{ area.right, area.bottom };
            ClientToScreen(rbx, &tl); ClientToScreen(rbx, &br);
            area = { tl.x, tl.y, br.x, br.y };
            float dpi = GetDpiForWindow(rbx) / 96.f;
            if (dpi <= 0) dpi = 1;
            float k = dpi * std::clamp(c.scale, 0.6f, 2.f);
            double sec = Seconds();
            std::string big, tail; Display(c, sec, big, tail);
            bool blink = alarm && Blink(doneAt);
            char key[260];
            snprintf(key, sizeof key, "%ld,%ld,%ld,%ld,%.3f,%d,%d,%d,%d,%d,%s%s,%d,%d,%d,%d,%d,%d", area.left, area.top, area.right, area.bottom, k, c.opacity, c.runKey,
                     c.hints, c.mode, running, big.c_str(), tail.c_str(), doneAt != 0, blink, g_hover, g_tray, g_drag, c.minutes);
            if (!visible || lastKey != key) {
                if (alarm) { ShowEdges(&area, dpi, blink); edges = true; }
                else if (edges) { ShowEdges(nullptr, 0, false); edges = false; }
                Render(c, area, k, sec, running);   // after the edges, so the panel stays on top of them
                lastKey = key; visible = true;
            }
        } else if (visible) {
            ShowWindow(g_wnd, SW_HIDE); visible = false; lastKey.clear(); g_height = 0;
            if (edges) { ShowEdges(nullptr, 0, false); edges = false; }
        }
        HANDLE hs[1] = { g_wake };
        // ~60 fps while the stopwatch runs so the milliseconds roll; the alarm blink and a countdown
        // need far less
        DWORD wait = visible && running && c.mode == 0 ? 15 : running || alarm ? 40 : 150;
        MsgWaitForMultipleObjects(1, hs, FALSE, wait, QS_ALLINPUT);
    }
    Silence();
    for (auto& e : g_edge) { if (e) DestroyWindow(e); e = nullptr; }
    DestroyWindow(g_wnd); g_wnd = nullptr;
    GdiplusShutdown(tok);
}

void TestShot(const wchar_t* path, double sec, bool running, int runKey, int mode) {
    ULONG_PTR tok; GdiplusStartupInput gsi; GdiplusStartup(&tok, &gsi, nullptr);
    SpeedrunCfg c; c.runKey = runKey; c.mode = mode >= 2 ? 1 : mode;
    if (mode == 2) { g_tray = true; c.minutes = 40; }   // 2: the timer with its length tray open
    if (c.mode == 1 && sec >= Length(c)) g_doneAt = GetTickCount64() - (mode == 3 ? 400 : 1);   // time's up: 3 = the dark half of the blink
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
