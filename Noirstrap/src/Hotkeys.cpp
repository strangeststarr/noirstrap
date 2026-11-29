#include "Hotkeys.h"
#include "Config.h"
#include "Util.h"
#include <map>

namespace hotkeys {

static HWND g_target = nullptr;
static bool g_registered = false;
static int g_ovKey = -1, g_filterCombo = -1, g_musicCombo = -2, g_replayCombo = -2, g_crossCombo = -2, g_afkCombo = -2, g_timerShow = -2, g_timerRun = -2, g_rejoin = -2;   // what's currently registered
enum : int { kIdOverlay = 101, kIdFilter = 102, kIdMusic = 103, kIdReplay = 104, kIdCross = 105, kIdAfk = 106, kIdTimerShow = 107, kIdTimerCycle = 108, kIdRejoin = 109 };

static bool RelevantForeground() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId()) return true;
    static std::map<DWORD, bool> cache;
    auto it = cache.find(pid);
    if (it != cache.end()) return it->second;
    bool r = false;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH]; DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, buf, &n)) r = _wcsicmp(fs::path(buf).filename().c_str(), L"RobloxPlayerBeta.exe") == 0;
        CloseHandle(h);
    }
    if (cache.size() > 256) cache.clear();
    cache[pid] = r;
    return r;
}

static void FilterKeys(int combo, UINT& mods, UINT& vk) {
    switch (combo) {
        case 1:  mods = MOD_ALT; vk = 'G'; break;
        case 2:  mods = MOD_CONTROL | MOD_SHIFT; vk = 'F'; break;
        default: mods = MOD_ALT; vk = 'X'; break;
    }
}

static void MusicKeys(int combo, UINT& mods, UINT& vk) {
    switch (combo) {
        case 1:  mods = MOD_ALT; vk = 'N'; break;
        case 2:  mods = MOD_CONTROL | MOD_SHIFT; vk = 'M'; break;
        default: mods = MOD_ALT; vk = 'M'; break;
    }
}

static void ReplayKeys(int combo, UINT& mods, UINT& vk) {
    switch (combo) {
        case 1:  mods = MOD_ALT; vk = 'V'; break;   // (was Alt+R, which is now rejoin)
        case 2:  mods = MOD_CONTROL | MOD_SHIFT; vk = 'R'; break;
        default: mods = MOD_ALT; vk = 'C'; break;
    }
}

static void CrossKeys(int combo, UINT& mods, UINT& vk) {
    switch (combo) {
        case 1:  mods = MOD_ALT; vk = 'K'; break;
        case 2:  mods = MOD_CONTROL | MOD_SHIFT; vk = 'H'; break;
        default: mods = MOD_ALT; vk = 'H'; break;
    }
}

static void AfkKeys(int combo, UINT& mods, UINT& vk) {
    switch (combo) {
        case 1:  mods = MOD_ALT; vk = 'Q'; break;
        case 2:  mods = MOD_CONTROL | MOD_SHIFT; vk = 'A'; break;
        default: mods = MOD_ALT; vk = 'A'; break;
    }
}

static void TimerShowKeys(int combo, UINT& mods, UINT& vk) {
    switch (combo) {
        case 1:  mods = MOD_ALT; vk = 'Y'; break;
        case 2:  mods = MOD_CONTROL | MOD_SHIFT; vk = 'T'; break;
        default: mods = MOD_ALT; vk = 'T'; break;
    }
}

// The timer's one key. Plain F-keys are registered without modifiers, so Shift + F1..F5
// (Roblox's own stats views) still reach the game.
static void TimerRunKeys(int combo, UINT& mods, UINT& vk) {
    mods = 0;
    switch (combo) {
        case 1:  vk = VK_F4; break;
        case 2:  vk = VK_F5; break;
        case 3:  vk = VK_HOME; break;
        case 4:  mods = MOD_ALT; vk = 'S'; break;
        default: vk = VK_F1; break;
    }
}

static void Unregister() {
    if (!g_registered) return;
    UnregisterHotKey(g_target, kIdOverlay);
    UnregisterHotKey(g_target, kIdFilter);
    UnregisterHotKey(g_target, kIdMusic);
    UnregisterHotKey(g_target, kIdReplay);
    UnregisterHotKey(g_target, kIdCross);
    UnregisterHotKey(g_target, kIdAfk);
    UnregisterHotKey(g_target, kIdTimerShow);
    UnregisterHotKey(g_target, kIdTimerCycle);
    UnregisterHotKey(g_target, kIdRejoin);
    g_registered = false;
}

static void Register(int ovKey, int filterCombo, int musicCombo, int replayCombo, int crossCombo, int afkCombo, int timerShow, int timerRun, int rejoin) {
    Unregister();
    UINT mods, vk;
    if (!RegisterHotKey(g_target, kIdOverlay, MOD_NOREPEAT, (UINT)ovKey))
        util::Log("hotkeys: %s is taken by another app", KeyName(ovKey));
    FilterKeys(filterCombo, mods, vk);
    if (!RegisterHotKey(g_target, kIdFilter, mods | MOD_NOREPEAT, vk))
        util::Log("hotkeys: %s is taken by another app", FilterComboName(filterCombo));
    if (musicCombo >= 0) {
        MusicKeys(musicCombo, mods, vk);
        if (!RegisterHotKey(g_target, kIdMusic, mods | MOD_NOREPEAT, vk))
            util::Log("hotkeys: %s is taken by another app", MusicComboName(musicCombo));
    }
    if (replayCombo >= 0) {
        ReplayKeys(replayCombo, mods, vk);
        if (!RegisterHotKey(g_target, kIdReplay, mods | MOD_NOREPEAT, vk)) util::Log("hotkeys: replay key is taken by another app");
    }
    if (crossCombo >= 0) {
        CrossKeys(crossCombo, mods, vk);
        if (!RegisterHotKey(g_target, kIdCross, mods | MOD_NOREPEAT, vk)) util::Log("hotkeys: crosshair key is taken by another app");
    }
    if (afkCombo >= 0) {
        AfkKeys(afkCombo, mods, vk);
        if (!RegisterHotKey(g_target, kIdAfk, mods | MOD_NOREPEAT, vk)) util::Log("hotkeys: anti-afk key is taken by another app");
    }
    if (timerShow >= 0) {
        TimerShowKeys(timerShow, mods, vk);
        if (!RegisterHotKey(g_target, kIdTimerShow, mods | MOD_NOREPEAT, vk)) util::Log("hotkeys: timer show key is taken by another app");
        TimerRunKeys(timerRun, mods, vk);
        if (!RegisterHotKey(g_target, kIdTimerCycle, mods | MOD_NOREPEAT, vk)) util::Log("hotkeys: timer key is taken by another app");
    }
    if (rejoin > 0 && !RegisterHotKey(g_target, kIdRejoin, MOD_ALT | MOD_NOREPEAT, 'R')) util::Log("hotkeys: Alt + R is taken by another app");
    g_registered = true;
    g_rejoin = rejoin;
    g_timerShow = timerShow; g_timerRun = timerRun;
    g_afkCombo = afkCombo;
    g_ovKey = ovKey; g_filterCombo = filterCombo; g_musicCombo = musicCombo; g_replayCombo = replayCombo; g_crossCombo = crossCombo;
}

void Start(HWND target) { g_target = target; Update(); }

void Update() {
    if (!g_target) return;
    int ov, fc, mc, rc, cc, ac, ts, tc, rj;
    {
        std::lock_guard lk(config::Mutex());
        auto& c = config::Get();
        ov = c.overlayKey; fc = c.filterKey; mc = c.music ? c.musicKey : -1;
        rc = c.replay.enabled ? c.replay.key : -1;
        bool anyCross = c.crosshair.enabled;
        for (auto& [u, p] : c.games.profiles) if (p.enabled && p.crosshair == 1) anyCross = true;
        cc = anyCross ? c.crosshair.key : -1;
        ac = c.afk.enabled ? c.afk.key : -1;
        ts = c.speedrun.enabled ? c.speedrun.key : -1;
        tc = c.speedrun.runKey;
        rj = c.games.rejoinKey ? 1 : 0;
    }
    bool want = RelevantForeground();
    if (!want) { Unregister(); return; }
    if (!g_registered || ov != g_ovKey || fc != g_filterCombo || mc != g_musicCombo || rc != g_replayCombo || cc != g_crossCombo || ac != g_afkCombo || ts != g_timerShow || tc != g_timerRun || rj != g_rejoin)
        Register(ov, fc, mc, rc, cc, ac, ts, tc, rj);
}

bool OnHotKey(WPARAM id) {
    WPARAM what = id == kIdOverlay ? kOverlay : id == kIdFilter ? kFilterPanel : id == kIdMusic ? kMusicPanel
                : id == kIdReplay ? kReplay : id == kIdCross ? kCrosshair : id == kIdAfk ? kAfkPanel
                : id == kIdTimerShow ? kTimerShow : id == kIdTimerCycle ? kTimerCycle : id == kIdRejoin ? kRejoin : 0;
    if (!what) return false;
    PostMessageW(g_target, WM_NOIR_HOTKEY, what, 0);
    return true;
}

void Stop() { Unregister(); g_target = nullptr; }

const char* KeyName(int vk) {
    switch (vk) {
        case VK_F2: return "F2"; case VK_F3: return "F3"; case VK_F4: return "F4"; case VK_F6: return "F6";
        case VK_F7: return "F7"; case VK_F8: return "F8"; case VK_INSERT: return "Insert"; case VK_HOME: return "Home";
        case VK_PAUSE: return "Pause"; case VK_SCROLL: return "Scroll Lock";
    }
    return "?";
}

const char* FilterComboName(int idx) {
    switch (idx) { case 0: return "Alt + X"; case 1: return "Alt + G"; case 2: return "Ctrl + Shift + F"; }
    return "?";
}

const char* AfkComboName(int idx) {
    switch (idx) { case 0: return "Alt + A"; case 1: return "Alt + Q"; case 2: return "Ctrl + Shift + A"; }
    return "?";
}

const char* MusicComboName(int idx) {
    switch (idx) { case 0: return "Alt + M"; case 1: return "Alt + N"; case 2: return "Ctrl + Shift + M"; }
    return "?";
}

}
