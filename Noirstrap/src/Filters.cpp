#include "Filters.h"
#include "Games.h"
#include "Util.h"
#include <magnification.h>
#include <shellapi.h>
#include <thread>
#include <map>
#include <cmath>
#include <algorithm>
#include <cstring>

namespace filters {

using Ramp = WORD[3][256];

static std::thread g_thread;
static std::atomic<bool> g_run{false};
static std::atomic<bool> g_force{false};     // ignore focus (panel open)
static std::atomic<bool> g_preview{false};   // ignore focus AND the enabled switch (hold-to-test)
static std::atomic<float> g_strength{1.f};
static std::atomic<bool> g_active{false};

static bool g_magOk = false;
static bool g_magApplied = false;

struct DevState { Ramp orig; };
static std::map<std::wstring, DevState> g_devs;   // device name -> original ramp
static std::wstring g_curDev;                       // device currently modified
static FilterPreset g_curPreset;
static bool g_haveCur = false;

// ---------------------------------------------------------------- math
static float Curve(const FilterPreset& f, float x, int ch) {
    x = std::clamp(x, 0.f, 1.f);
    float y = std::pow(x, 1.f / std::max(0.1f, f.gamma));
    y *= f.exposure;
    y = (y - 0.5f) * f.contrast + 0.5f + f.brightness;
    float t = f.temperature;
    if (ch == 0) y *= 1.f + 0.12f * t;
    if (ch == 1) y *= 1.f + 0.03f * t;
    if (ch == 2) y *= 1.f - 0.14f * t;
    return std::clamp(y, 0.f, 1.f);
}

static void Saturate(float s, float rgb[3]) {
    float L = 0.2126f * rgb[0] + 0.7152f * rgb[1] + 0.0722f * rgb[2];
    for (int i = 0; i < 3; ++i) rgb[i] = std::clamp(L + (rgb[i] - L) * s, 0.f, 1.f);
}

void Preview(const FilterPreset& f, float rgb[3]) {
    Saturate(f.saturation, rgb);              // DWM color matrix runs first
    for (int c = 0; c < 3; ++c) rgb[c] = Curve(f, rgb[c], c); // then the display ramp
}

// ---------------------------------------------------------------- gamma ramp
static fs::path BackupPath(const std::wstring& dev) {
    std::wstring n = dev;
    for (auto& ch : n) if (!iswalnum(ch)) ch = L'_';
    return util::AppDir() / (L"gamma_backup" + n + L".bin");
}

static HDC DevDC(const std::wstring& dev) { return CreateDCW(L"DISPLAY", dev.c_str(), nullptr, nullptr); }

static bool RememberOriginal(const std::wstring& dev) {
    if (g_devs.count(dev)) return true;
    HDC dc = DevDC(dev);
    if (!dc) return false;
    DevState st{};
    BOOL ok = GetDeviceGammaRamp(dc, st.orig);
    DeleteDC(dc);
    if (!ok) return false;
    g_devs[dev] = st;
    // crash safety: if we die with the ramp modified, the next start restores this
    std::string blob(sizeof(Ramp), '\0');
    memcpy(blob.data(), st.orig, sizeof(Ramp));
    util::WriteFileBytes(BackupPath(dev), blob);
    return true;
}

static void RestoreDevice(const std::wstring& dev) {
    auto it = g_devs.find(dev);
    if (it == g_devs.end()) return;
    HDC dc = DevDC(dev);
    if (dc) { SetDeviceGammaRamp(dc, it->second.orig); DeleteDC(dc); }
    std::error_code ec;
    fs::remove(BackupPath(dev), ec);
}

static void RestoreBackupsFromCrash() {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(util::AppDir(), ec)) {
        std::wstring n = e.path().filename().wstring();
        if (n.rfind(L"gamma_backup", 0) != 0) continue;
        std::string blob;
        if (util::ReadFileBytes(e.path(), blob) && blob.size() == sizeof(Ramp)) {
            // file name encodes \\.\DISPLAYn as ____DISPLAYn
            std::wstring dev = n.substr(12, n.size() - 12 - 4);
            size_t p = dev.find(L"DISPLAY");
            if (p != std::wstring::npos) {
                dev = L"\\\\.\\" + dev.substr(p);
                HDC dc = DevDC(dev);
                if (dc) {
                    Ramp r; memcpy(r, blob.data(), sizeof(Ramp));
                    SetDeviceGammaRamp(dc, r);
                    DeleteDC(dc);
                    util::Log("filters: restored gamma left over from a previous session on %s", util::Narrow(dev).c_str());
                }
            }
        }
        fs::remove(e.path(), ec);
    }
}

// Windows refuses ramps that stray too far from identity (GdiIcmGammaRange). Find the
// strongest blend between the original and the target that it accepts.
static float ApplyRamp(const std::wstring& dev, const FilterPreset& f) {
    if (!RememberOriginal(dev)) return 0.f;
    const Ramp& orig = g_devs[dev].orig;
    Ramp target;
    for (int c = 0; c < 3; ++c)
        for (int i = 0; i < 256; ++i) {
            float base = orig[c][i] / 65535.f;  // build on top of the user's calibration
            target[c][i] = (WORD)std::lround(Curve(f, base, c) * 65535.f);
        }
    HDC dc = DevDC(dev);
    if (!dc) return 0.f;
    auto blendSet = [&](float k) {
        Ramp r;
        for (int c = 0; c < 3; ++c)
            for (int i = 0; i < 256; ++i)
                r[c][i] = (WORD)std::lround(orig[c][i] + k * ((float)target[c][i] - orig[c][i]));
        return SetDeviceGammaRamp(dc, r) != FALSE;
    };
    float applied = 0.f;
    if (blendSet(1.f)) applied = 1.f;
    else {
        float lo = 0.f, hi = 1.f;
        for (int it = 0; it < 7; ++it) {
            float mid = (lo + hi) * 0.5f;
            if (blendSet(mid)) lo = mid; else hi = mid;
        }
        if (lo > 0.f) blendSet(lo);
        applied = lo;
    }
    DeleteDC(dc);
    return applied;
}

// ---------------------------------------------------------------- magnification
static void ApplySaturation(float s) {
    if (!g_magOk) return;
    MAGCOLOREFFECT e{};
    const float w[3] = { 0.2126f, 0.7152f, 0.0722f };
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            e.transform[i][j] = (1.f - s) * w[i] + (i == j ? s : 0.f);
    e.transform[3][3] = 1.f; e.transform[4][4] = 1.f;
    MagSetFullscreenColorEffect(&e);
    g_magApplied = std::fabs(s - 1.f) > 0.001f;
}

static void ClearSaturation() {
    if (!g_magOk || !g_magApplied) return;
    MAGCOLOREFFECT e{};
    for (int i = 0; i < 5; ++i) e.transform[i][i] = 1.f;
    MagSetFullscreenColorEffect(&e);
    g_magApplied = false;
}

// ---------------------------------------------------------------- loop
static bool SamePreset(const FilterPreset& a, const FilterPreset& b) {
    return a.exposure == b.exposure && a.brightness == b.brightness && a.contrast == b.contrast &&
           a.gamma == b.gamma && a.saturation == b.saturation && a.temperature == b.temperature;
}

static bool IsRobloxPid(DWORD pid) {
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

static void ClearAll() {
    if (!g_curDev.empty()) RestoreDevice(g_curDev);
    g_curDev.clear();
    ClearSaturation();
    g_haveCur = false;
    g_active = false;
}

static void Loop() {
    g_magOk = MagInitialize() != FALSE;
    util::Log("filters: magnification %s", g_magOk ? "ok" : "unavailable");
    RestoreBackupsFromCrash();
    HMONITOR lastRobloxMon = nullptr;

    while (g_run) {
        FilterPreset p; bool enabled, onlyRoblox;
        GameProfile prof;
        bool hasProf = games::ActiveProfile(prof) && !prof.filter.empty();   // before taking the config lock
        {
            std::lock_guard lk(config::Mutex());
            auto& c = config::Get();
            bool valid = c.activeFilter >= 0 && c.activeFilter < (int)c.filters.size();
            enabled = c.filtersEnabled && valid;
            onlyRoblox = c.filterOnlyRoblox;
            if (valid) p = c.filters[c.activeFilter];
            if (!valid) g_preview = false;
            if (hasProf && !g_preview) {   // this game has its own filter
                if (prof.filter == "Off") enabled = false;
                else for (auto& f : c.filters) if (f.name == prof.filter) { p = f; enabled = true; }
            }
        }
        HWND fg = GetForegroundWindow();
        DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
        bool robloxFront = fg && IsRobloxPid(pid);
        if (robloxFront) lastRobloxMon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);

        bool want = (enabled && (!onlyRoblox || robloxFront || g_force)) || g_preview;
        if (want) {
            HMONITOR mon = robloxFront ? lastRobloxMon : (lastRobloxMon ? lastRobloxMon : MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY));
            MONITORINFOEXW mi{}; mi.cbSize = sizeof mi;
            GetMonitorInfoW(mon, &mi);
            std::wstring dev = mi.szDevice;
            if (!g_haveCur || dev != g_curDev || !SamePreset(p, g_curPreset)) {
                if (!g_curDev.empty() && dev != g_curDev) RestoreDevice(g_curDev);
                float k = ApplyRamp(dev, p);
                g_strength = k;
                g_curDev = dev;
                if (std::fabs(p.saturation - 1.f) > 0.001f) ApplySaturation(p.saturation); else ClearSaturation();
                g_curPreset = p; g_haveCur = true; g_active = true;
                util::Log("filters: \"%s\" on %s at %.0f%% strength", p.name.c_str(), util::Narrow(dev).c_str(), k * 100);
            }
        } else if (g_haveCur) {
            ClearAll();
        }
        Sleep(50);
    }
    ClearAll();
    if (g_magOk) MagUninitialize();
}

void Start() { g_run = true; g_thread = std::thread(Loop); }
void Stop() { g_run = false; if (g_thread.joinable()) g_thread.join(); }
void SetForce(bool on) { g_force = on; }
void SetPreview(bool on) { g_preview = on; }
float AppliedStrength() { return g_strength; }
bool Active() { return g_active; }

bool GammaRangeUnlocked() {
    DWORD v = 0, sz = sizeof v;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ICM", L"GdiIcmGammaRange",
                     RRF_RT_REG_DWORD, nullptr, &v, &sz) != ERROR_SUCCESS) return false;
    return v >= 256;
}

bool UnlockGammaRange() {
    SHELLEXECUTEINFOW sei{ sizeof sei };
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = L"reg.exe";
    sei.lpParameters = L"add \"HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ICM\" /v GdiIcmGammaRange /t REG_DWORD /d 256 /f";
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) return false;
    if (sei.hProcess) { WaitForSingleObject(sei.hProcess, 15000); CloseHandle(sei.hProcess); }
    return GammaRangeUnlocked();
}

}
