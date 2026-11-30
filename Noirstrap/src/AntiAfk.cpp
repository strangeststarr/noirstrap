#include "AntiAfk.h"
#include "Config.h"
#include "Util.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <algorithm>
#include <cmath>
#include <string>
#include "Hotkeys.h"
#include "SysMonitor.h"
#include <vector>
#include <map>
#include "Lang.h"
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
using namespace Gdiplus;

namespace afk {

static std::thread g_thread;
static std::atomic<bool> g_run{ false };
static std::atomic<HWND> g_target{ nullptr };
static std::atomic<bool> g_on{ false };
static std::atomic<int> g_state{ (int)State::Off };
static std::thread g_badgeThread;

// ------------------------------------------------------------------ on-screen badge
// While it's running, a small pill sits at the top centre of the game window so it's never
// forgotten: pulsing dot, "ANTI-AFK ON", and the key that stops it. Click-through, never focused.
static void PaintBadge(Graphics& g, int W, int H, float k, float pulse, const std::string& keyName) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.Clear(Color(0, 0, 0, 0));
    float r = H * 0.5f - 1;
    GraphicsPath path;
    path.AddArc(1.f, 1.f, r * 2, r * 2, 90, 180);
    path.AddArc(W - 1 - r * 2, 1.f, r * 2, r * 2, 270, 180);
    path.CloseFigure();
    SolidBrush bg(Color(215, 10, 10, 11));
    g.FillPath(&bg, &path);
    Pen border(Color(70, 255, 255, 255), 1.f * k);
    g.DrawPath(&border, &path);
    float cx = 16 * k, cy = H * 0.5f;
    SolidBrush halo(Color((BYTE)(70 * pulse), 255, 255, 255));
    float hr = (4 + 3 * pulse) * k;
    g.FillEllipse(&halo, cx - hr, cy - hr, hr * 2, hr * 2);
    SolidBrush dot(Color(255, 255, 255, 255));
    g.FillEllipse(&dot, cx - 3.5f * k, cy - 3.5f * k, 7 * k, 7 * k);
    FontFamily ff(L"Segoe UI Semibold");
    Font f1(&ff, 9.5f * k, FontStyleRegular, UnitPoint);
    Font f2(&ff, 9.f * k, FontStyleRegular, UnitPoint);
    std::wstring t1 = util::Widen(lang::T("ANTI-AFK ON"));
    std::wstring t2 = util::Widen(std::string("·  ") + keyName + " " + lang::T("to stop"));
    StringFormat sf; sf.SetLineAlignment(StringAlignmentCenter);
    RectF box;
    g.MeasureString(t1.c_str(), -1, &f1, PointF(0, 0), &box);
    SolidBrush white(Color(255, 245, 245, 245)), dim(Color(255, 150, 150, 150));
    g.DrawString(t1.c_str(), -1, &f1, RectF(28 * k, 0, (float)W, (float)H), &sf, &white);
    g.DrawString(t2.c_str(), -1, &f2, RectF(28 * k + box.Width + 2 * k, 0, (float)W, (float)H), &sf, &dim);
}

static int BadgeWidth(float k, const std::string& keyName) {
    // measured once per size with a throwaway bitmap
    Bitmap b(1, 1);
    Graphics g(&b);
    FontFamily ff(L"Segoe UI Semibold");
    Font f1(&ff, 9.5f * k, FontStyleRegular, UnitPoint), f2(&ff, 9.f * k, FontStyleRegular, UnitPoint);
    RectF a, c;
    g.MeasureString(util::Widen(lang::T("ANTI-AFK ON")).c_str(), -1, &f1, PointF(0, 0), &a);
    g.MeasureString(util::Widen(std::string("·  ") + keyName + " " + lang::T("to stop")).c_str(), -1, &f2, PointF(0, 0), &c);
    return (int)std::ceil(28 * k + a.Width + 2 * k + c.Width + 12 * k);
}

static LRESULT CALLBACK BadgeProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}

static void BadgeLoop() {
    ULONG_PTR tok; GdiplusStartupInput gsi; GdiplusStartup(&tok, &gsi, nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = BadgeProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NoirAfkBadge";
    RegisterClassW(&wc);
    HWND wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                               wc.lpszClassName, L"Noir Anti-AFK", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    bool shown = false;
    while (g_run) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        HWND t = g_target;
        bool want = (State)g_state.load() == State::Running && t && IsWindow(t) && !IsIconic(t) && GetForegroundWindow() == t;
        if (want) {
            int keyIdx; { std::lock_guard lk(config::Mutex()); keyIdx = config::Get().afk.key; }
            std::string keyName = hotkeys::AfkComboName(keyIdx);
            float k = GetDpiForWindow(t) / 96.f; if (k <= 0) k = 1;
            RECT area; GetClientRect(t, &area);
            POINT tl{ area.left, area.top }, br{ area.right, area.bottom };
            ClientToScreen(t, &tl); ClientToScreen(t, &br);
            int W = BadgeWidth(k, keyName), H = (int)std::ceil(30 * k);
            float pulse = 0.5f + 0.5f * std::sin(GetTickCount64() / 1000.f * 3.f);
            HDC screen = GetDC(nullptr);
            HDC mem = CreateCompatibleDC(screen);
            BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
            void* bits = nullptr;
            HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            HGDIOBJ old = SelectObject(mem, dib);
            { Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)bits); Graphics g(&bmp); PaintBadge(g, W, H, k, pulse, keyName); }
            POINT dst{ (tl.x + br.x) / 2 - W / 2, tl.y + (LONG)(10 * k) }, src{ 0, 0 };
            SIZE sz{ W, H };
            BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            UpdateLayeredWindow(wnd, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
            if (!shown) { SetWindowPos(wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW); shown = true; }
            SelectObject(mem, old); DeleteObject(dib); DeleteDC(mem); ReleaseDC(nullptr, screen);
        } else if (shown) { ShowWindow(wnd, SW_HIDE); shown = false; }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, shown ? 80 : 250, QS_ALLINPUT);
    }
    DestroyWindow(wnd);
    GdiplusShutdown(tok);
}

void PreviewBadge(const std::wstring& png) {
    ULONG_PTR tok; GdiplusStartupInput gsi; GdiplusStartup(&tok, &gsi, nullptr);
    {
        float k = 1.5f;
        std::string keyName = hotkeys::AfkComboName(0);
        int W = BadgeWidth(k, keyName), H = (int)std::ceil(30 * k);
        Bitmap bmp(W + 40, H + 40, PixelFormat32bppARGB);
        Graphics g(&bmp);
        g.Clear(Color(255, 70, 90, 110));   // stand-in for a game behind it
        Bitmap badge(W, H, PixelFormat32bppARGB);
        { Graphics gb(&badge); PaintBadge(gb, W, H, k, 0.8f, keyName); }
        g.DrawImage(&badge, 20, 20);
        CLSID clsid{}; UINT n = 0, sz = 0; GetImageEncodersSize(&n, &sz);
        std::string buf(sz, '\0'); auto* enc = (ImageCodecInfo*)buf.data(); GetImageEncoders(n, sz, enc);
        for (UINT i = 0; i < n; ++i) if (wcscmp(enc[i].MimeType, L"image/png") == 0) clsid = enc[i].Clsid;
        bmp.Save(png.c_str(), &clsid, nullptr);
    }
    GdiplusShutdown(tok);
}

// Keys go in as hardware scan codes (what a real keyboard sends), and a key-down is only ever sent
// while the target Roblox window is the one in front (checked right before each one). Key-ups are
// always sent so nothing stays held.
static std::atomic<DWORD> g_lastInject{ 0 };   // GetTickCount() of our last key, to tell it apart from yours

static void KeyTo(HWND t, WORD vk, bool down) {
    if (down && GetForegroundWindow() != t) return;
    g_lastInject = GetTickCount();
    bool ext = vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN;
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (ext ? KEYEVENTF_EXTENDEDKEY : 0) | (down ? 0 : KEYEVENTF_KEYUP);
    SendInput(1, &in, sizeof in);
}
static void Key(WORD vk, bool down) { KeyTo(g_target.load(), vk, down); }

struct Held {
    bool left = false, up = false, w = false, s = false;
    void Set(WORD vk, bool& flag, bool want) { if (flag != want) { Key(vk, want); flag = want; } }
    void ReleaseAll() { Set(VK_LEFT, left, false); Set(VK_UP, up, false); Set('W', w, false); Set('S', s, false); }
};

// Roblox only reads keys while its window has focus (posted key messages are ignored). So while
// you're in another window, "keep it going" nudges it: bring the window up for about a second,
// move, and hand focus straight back to whatever you were using. It never switches while you're
// busy: it waits until nothing (keys, clicks, mouse moves) has happened for kQuietMs, however long
// that takes, so it can't pull you out of a fight. If you grab the mouse mid-nudge it hands back at once.
static std::atomic<uint64_t> g_nextNudge{ 0 };
static std::atomic<bool> g_waitingQuiet{ false };   // a nudge is due, but you're busy
static const uint64_t kQuietMs = 3000;

// How long since YOU last touched the keyboard or mouse. Windows counts our own keys as input too,
// so input that lands right after one of ours is ignored (polled every loop, so yours still shows up).
static DWORD g_userInput = GetTickCount();
static DWORD g_seenInput = 0;
static void TrackInput() {
    LASTINPUTINFO li{ sizeof li };
    if (!GetLastInputInfo(&li) || li.dwTime == g_seenInput) return;
    g_seenInput = li.dwTime;
    DWORD inj = g_lastInject;
    if (!(li.dwTime >= inj && li.dwTime - inj < 120)) g_userInput = li.dwTime;
}
static uint64_t IdleMs() {
    TrackInput();
    return GetTickCount() - g_userInput;
}

static bool WaitFront(HWND w, int ms) {
    for (int i = 0; i < ms / 10; ++i) { if (GetForegroundWindow() == w) return true; Sleep(10); }
    return GetForegroundWindow() == w;
}

// Each client remembers whether its last press was W or S, so whatever interrupts it (a nudge,
// another client's turn, you looking away) the next press is the other one and the character
// never walks the same way twice in a row.
static std::map<HWND, bool> g_lastW;   // loop thread only
static std::map<HWND, int> g_debt;     // ms held W minus ms held S, per client (0 = right where it started)

static int WindowIndex(HWND w) {
    for (auto& r : sysmon::Get().roblox) if (r.hwnd == w) return r.index;
    return 0;
}

// Hold time for one window: what you set for "Roblox #N", else the main / other default.
static DWORD HoldFor(const AfkCfg& cfg, HWND w, bool main) {
    float s = main ? cfg.holdSec : cfg.tapSec;
    auto it = cfg.holds.find(std::to_string(WindowIndex(w)));
    if (it != cfg.holds.end()) s = it->second;
    return (DWORD)(std::clamp(s, 0.05f, 10.f) * 1000);
}

// While a nudge or a visit to the other clients has focus moved around (plus a second after),
// so the instant replay keeps filming your client instead of following the hop.
static std::atomic<uint64_t> g_visitUntil{ 0 };
struct VisitMark {
    VisitMark() { g_visitUntil = UINT64_MAX; }
    ~VisitMark() { g_visitUntil = GetTickCount64() + 1500; }
};
bool Visiting() { return GetTickCount64() < g_visitUntil.load(); }

static bool Nudge(const AfkCfg& cfg, Held& held) {
    HWND t = g_target.load(), prev = GetForegroundWindow();
    if (!t || !IsWindow(t)) return false;
    VisitMark vm;
    if (IsIconic(t)) ShowWindow(t, SW_RESTORE);
    SwitchToThisWindow(t, TRUE);
    if (!WaitFront(t, 500)) { util::Log("anti-afk: nudge couldn't bring the window up"); return false; }
    POINT p0{}; GetCursorPos(&p0);
    bool grabbed = false;   // you moved the mouse: stop and hand back right away
    auto wait = [&](DWORD ms) {
        for (DWORD e = 0; e < ms && !grabbed; e += 10) {
            POINT p{}; GetCursorPos(&p);
            if (std::abs(p.x - p0.x) + std::abs(p.y - p0.y) > 3 || GetForegroundWindow() != t) grabbed = true;
            else Sleep(10);
        }
    };
    wait(150);   // let Roblox notice it has focus
    if (cfg.mode == 0) {
        if (!grabbed) { held.Set(VK_LEFT, held.left, true); held.Set(VK_UP, held.up, true); wait(900); }
    } else {
        // both directions, starting with the opposite of the last press, so it ends where it started;
        // anything left over from a cut-short press is made up first
        DWORD hold = std::min<DWORD>(HoldFor(cfg, t, true), 3000);
        auto press = [&](bool w, DWORD ms) {
            if (grabbed || !ms) return;
            ULONGLONG t0 = GetTickCount64();
            if (w) { held.Set('W', held.w, true); wait(ms); held.Set('W', held.w, false); }
            else   { held.Set('S', held.s, true); wait(ms); held.Set('S', held.s, false); }
            int h = (int)(GetTickCount64() - t0);
            g_debt[t] += w ? h : -h;
            g_lastW[t] = w;
            if (!grabbed) wait(80);
        };
        int debt = g_debt[t];
        if (debt > 30) press(false, (DWORD)debt);
        else if (debt < -30) press(true, (DWORD)-debt);
        bool first = !g_lastW[t];
        press(first, hold);
        press(!first, hold);
    }
    held.ReleaseAll();
    if (grabbed) util::Log("anti-afk: you moved the mouse, handing back early");
    Sleep(40);
    if (prev && prev != t && IsWindow(prev)) SwitchToThisWindow(prev, TRUE);   // straight back to what you were doing
    util::Log("anti-afk: nudged");
    return true;
}

// The other clients: one quick tap each (W, then S, each held tapSec), then focus goes back to the
// window that was in front (your main client). Same rules as a nudge: only when you've been still,
// keys only while that window is in front, mouse movement hands back at once.
static std::atomic<uint64_t> g_nextOthers{ 0 };

static std::vector<HWND> OtherClients(HWND main) {
    std::vector<HWND> v;
    for (auto& r : sysmon::Get().roblox)
        if (r.hwnd && r.hwnd != main && IsWindow(r.hwnd) && IsWindowVisible(r.hwnd)) v.push_back(r.hwnd);
    return v;
}

static void TapOthers(const AfkCfg& cfg, Held& held) {
    HWND main = g_target.load(), prev = GetForegroundWindow();
    auto others = OtherClients(main);
    if (others.empty()) return;
    VisitMark vm;
    held.ReleaseAll();
    int done = 0;
    for (HWND o : others) {
        DWORD hold = std::min<DWORD>(HoldFor(cfg, o, false), 3000);
        if (IsIconic(o)) ShowWindow(o, SW_RESTORE);
        SwitchToThisWindow(o, TRUE);
        if (!WaitFront(o, 500)) { util::Log("anti-afk: couldn't bring another client up"); continue; }
        POINT p0{}; GetCursorPos(&p0);
        bool grabbed = false;
        auto wait = [&](DWORD ms) {
            for (DWORD e = 0; e < ms && !grabbed; e += 10) {
                POINT p{}; GetCursorPos(&p);
                if (std::abs(p.x - p0.x) + std::abs(p.y - p0.y) > 3 || GetForegroundWindow() != o) grabbed = true;
                else Sleep(10);
            }
        };
        wait(150);
        // both directions in one visit, so the character ends where it started. If a press was ever
        // cut short (you moved the mouse mid-tap), the exact missing time is made up first.
        auto press = [&](WORD vk, DWORD ms) {
            if (grabbed || !ms) return;
            ULONGLONG t0 = GetTickCount64();
            KeyTo(o, vk, true); wait(ms); KeyTo(o, vk, false);
            int held = (int)(GetTickCount64() - t0);
            g_debt[o] += vk == 'W' ? held : -held;
            g_lastW[o] = vk == 'W';
            if (!grabbed) wait(80);
        };
        int debt = g_debt[o];
        if (debt > 30) press('S', (DWORD)debt);
        else if (debt < -30) press('W', (DWORD)-debt);
        WORD first = g_lastW[o] ? 'S' : 'W', second = first == 'W' ? 'S' : 'W';
        press(first, hold);
        press(second, hold);
        KeyTo(o, 'W', false); KeyTo(o, 'S', false);
        ++done;
        if (grabbed) { util::Log("anti-afk: you moved the mouse, handing back early"); break; }
    }
    Sleep(40);
    HWND back = prev && IsWindow(prev) && std::find(others.begin(), others.end(), prev) == others.end() ? prev : main;
    if (back && IsWindow(back)) SwitchToThisWindow(back, TRUE);
    util::Log("anti-afk: tapped %d other client(s)", done);
}

static void Loop() {
    Held held;
    uint64_t phaseAt = 0, lastRepeat = 0;
    int phase = 0;              // W+S: 0 W down, 1 wait, 2 S down, 3 wait
    uint64_t phaseLen = 0;      // > 0: this press makes up for a cut-short one (its exact missing time)
    bool wasActive = false, wasOn = false;
    // a press in the main client ends (finished or cut short): book how long it really was held
    auto endPress = [&](HWND t, uint64_t now) {
        if (wasActive && (phase == 0 || phase == 2)) g_debt[t] += (phase == 0 ? 1 : -1) * (int)(now - phaseAt);
    };
    while (g_run) {
        AfkCfg cfg;
        { std::lock_guard lk(config::Mutex()); cfg = config::Get().afk; }
        HWND t = g_target;
        if (g_on && (!cfg.enabled || !t || !IsWindow(t))) {   // feature turned off or the client closed
            g_on = false;
            util::Log("anti-afk: stopped (%s)", !cfg.enabled ? "turned off" : "window closed");
        }
        uint64_t now = GetTickCount64();
        uint64_t every = (uint64_t)(std::clamp(cfg.nudgeMin, 1.f, 15.f) * 60000);
        uint64_t everyOther = (uint64_t)(std::clamp(cfg.othersMin, 0.5f, 15.f) * 60000);
        if (g_on && !wasOn) { g_nextNudge = now + every; g_nextOthers = now + std::min<uint64_t>(everyOther, 15000); }
        wasOn = g_on;
        uint64_t idle = IdleMs();   // polled every loop, so your own input is told apart from ours
        // the other clients get their tap when it's due and you've been still (asleep, AFK)
        // never cut the main client's W or S short: wait for the gap between its presses
        bool midHold = g_on && wasActive && cfg.mode == 1 && (phase == 0 || phase == 2) && GetForegroundWindow() == t;
        if (g_on && cfg.others && now >= g_nextOthers && !midHold) {
            if (OtherClients(t).empty()) g_nextOthers = now + 10000;
            else if (idle >= kQuietMs) { if (cfg.mode == 1) endPress(t, now); TapOthers(cfg, held); g_nextOthers = GetTickCount64() + everyOther; wasActive = false; continue; }
        }
        const bool front = g_on && GetForegroundWindow() == t;
        g_state = (int)(!g_on ? State::Off : front ? State::Running : cfg.background ? State::Background : State::Paused);
        if (!front) {
            held.ReleaseAll();
            if (t && cfg.mode == 1) endPress(t, now);   // you switched away mid-press: remember how much
            wasActive = false;
            // you're elsewhere: nudge when it's due AND you've been still for kQuietMs. No deadline: if you
            // keep playing it keeps waiting (checked again right before switching).
            bool due = g_on && cfg.background && now >= g_nextNudge;
            g_waitingQuiet = due && idle < kQuietMs;
            if (due && idle >= kQuietMs)
                g_nextNudge = GetTickCount64() + (Nudge(cfg, held) ? every : 30000);
            Sleep(60);
            continue;
        }
        g_waitingQuiet = false;
        g_nextNudge = now + every;   // in the window, it runs continuously; the timer starts when you leave
        if (!wasActive) {   // (back) in the main client: carry on with the opposite of its last press
            wasActive = true; phaseAt = now; lastRepeat = 0; phaseLen = 0;
            int debt = g_debt[t];
            if (cfg.mode == 1 && debt > 30)       { phase = 2; phaseLen = debt; }    // owes some S
            else if (cfg.mode == 1 && debt < -30) { phase = 0; phaseLen = -debt; }   // owes some W
            else phase = g_lastW[t] ? 2 : 0;
            if (cfg.mode == 1) g_lastW[t] = phase == 0;
        }

        if (cfg.mode == 0) {   // circle: Left + Up held; re-sent now and then like a held key's repeat
            held.Set('W', held.w, false); held.Set('S', held.s, false);
            held.Set(VK_LEFT, held.left, true); held.Set(VK_UP, held.up, true);
            if (now - lastRepeat > 1000) { Key(VK_LEFT, true); Key(VK_UP, true); lastRepeat = now; }
        } else {               // W, pause, S, pause
            held.Set(VK_LEFT, held.left, false); held.Set(VK_UP, held.up, false);
            uint64_t hold = HoldFor(cfg, t, true);
            uint64_t wait = (uint64_t)(std::clamp(cfg.intervalSec, 0.2f, 600.f) * 1000);
            uint64_t len = (phase % 2 == 0) ? (phaseLen ? phaseLen : hold) : wait;
            held.Set('W', held.w, phase == 0);
            held.Set('S', held.s, phase == 2);
            if (now - phaseAt >= len) {
                endPress(t, now);
                phaseLen = 0;
                phase = (phase + 1) % 4; phaseAt = now;
                if (phase == 0) g_lastW[t] = true;        // W goes down
                else if (phase == 2) g_lastW[t] = false;  // S goes down
            }
        }
        Sleep(15);
    }
    held.ReleaseAll();
}

bool WaitingForQuiet() { return (State)g_state.load() == State::Background && g_waitingQuiet; }

int SecondsToNudge() {
    if ((State)g_state.load() != State::Background) return -1;
    uint64_t n = g_nextNudge, now = GetTickCount64();
    return n > now ? (int)((n - now) / 1000) : 0;
}

void Start() { if (g_run) return; g_run = true; g_thread = std::thread(Loop); g_badgeThread = std::thread(BadgeLoop); }
void Stop() {
    g_on = false; g_run = false;
    if (g_thread.joinable()) g_thread.join();
    if (g_badgeThread.joinable()) g_badgeThread.join();
}

void Begin(HWND w) {
    g_target = w;
    g_on = w != nullptr;
    util::Log("anti-afk: started");
}
void End() { if (g_on) util::Log("anti-afk: stopped"); g_on = false; }
State GetState() { return (State)g_state.load(); }
HWND Target() { return g_on ? g_target.load() : nullptr; }

}
