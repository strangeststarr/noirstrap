#include "Launcher.h"
#include "Installer.h"
#include "Tweaks.h"
#include "Config.h"
#include "SysMonitor.h"
#include "Games.h"
#include "Mods.h"
#include "Util.h"
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <atomic>

namespace launcher {

static std::thread g_thread;
static std::mutex g_mx;
static std::condition_variable g_cv;
static std::deque<std::string> g_queue;
static bool g_stop = false;
static std::atomic<bool> g_busy{false};
static std::string g_status = "Ready";
static float g_frac = -1.f;
static std::string g_error;
static std::atomic<uint64_t> g_lastLaunch{0};
static std::atomic<bool> g_updating{false};
static std::string g_updatedVersion;
static HWND g_notify = nullptr;
static std::thread g_timer;
static const char* kUpdateTag = "update";

static void SetStatus(const std::string& s, float f) {
    std::lock_guard lk(g_mx);
    g_status = s; g_frac = f;
}

static void Fail(const std::string& e) {
    util::Log("launch failed: %s", e.c_str());
    std::lock_guard lk(g_mx);
    g_error = e; g_status = "Launch failed"; g_frac = -1.f;
}

// roblox-player:...placeId%3D123...  /  roblox://experiences/start?placeId=123
static uint64_t PlaceFromUri(const std::string& uri) {
    for (const char* k : { "placeId%3D", "placeId=", "placeid%3D", "placeid=" }) {
        auto p = uri.find(k);
        if (p != std::string::npos) return strtoull(uri.c_str() + p + strlen(k), nullptr, 10);
    }
    return 0;
}

static void DoLaunch(const std::string& uri) {
    installer::Result inst = installer::EnsureLatest(SetStatus);
    if (!inst.ok) { Fail(inst.err.empty() ? "Install failed." : inst.err); return; }
    if (!installer::EnsureWebView2(SetStatus, inst.version))
        util::Log("WebView2 runtime missing and couldn't be installed; Roblox may show a blank window");
    if (inst.fallback) util::Log("using fallback install at %s (%s)", util::Narrow(inst.versionDir.wstring()).c_str(), inst.err.c_str());

    Config c;
    { std::lock_guard lk(config::Mutex()); c = config::Get(); }

    SetStatus("Applying tweaks", -1);
    fs::path exe = inst.versionDir / L"RobloxPlayerBeta.exe";
    tweaks::ApplyFlags(inst.versionDir, c);
    tweaks::ApplyGpuPreference(exe, c.highPerfGpu);

    if (!inst.fallback) mods::Apply(inst.versionDir, c.mods);

    // Launching straight into a game that has its own FPS cap (per-game profile)
    uint64_t place = PlaceFromUri(uri);
    if (place) {
        uint64_t u = games::UniverseOfPlace(place);
        auto it = c.games.profiles.find(std::to_string(u));
        if (u && it != c.games.profiles.end() && it->second.enabled && it->second.fpsCap >= 0) {
            c.fpsUnlock = true;
            c.fpsCap = it->second.fpsCap;
            util::Log("profile: %s uses an FPS cap of %d", it->second.name.c_str(), c.fpsCap);
        }
    }

    // Files a running client has open can't be touched; these wait for a "cold" launch.
    if (sysmon::RobloxCount() == 0) {
        tweaks::ApplyGlobalSettings(c);
        if (!inst.fallback) tweaks::ApplyTextureStrip(inst.versionDir, c.stripTextures);
    }

    SetStatus("Starting Roblox", -1);
    std::wstring cmd = L"\"" + exe.wstring() + L"\" ";
    cmd += uri.empty() ? L"--app" : util::Widen(uri);

    DWORD prio = c.priority == 2 ? HIGH_PRIORITY_CLASS : c.priority == 1 ? ABOVE_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS;
    STARTUPINFOW si{ sizeof si };
    PROCESS_INFORMATION pi{};
    std::wstring wd = inst.versionDir.wstring();
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, prio, nullptr, wd.c_str(), &si, &pi)) {
        Fail("Couldn't start RobloxPlayerBeta.exe (error " + std::to_string(GetLastError()) + ")");
        return;
    }
    sysmon::NoteLaunched(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    g_lastLaunch = GetTickCount64();
    util::Log("launched pid %lu (%s)", pi.dwProcessId, uri.empty() ? "app" : "uri");
    SetStatus(inst.fallback ? "Launched (using existing Roblox install)" : "Launched", 1.f);
}

static void DoUpdateCheck() {
    std::string before = installer::Current().version;
    installer::Result r = installer::EnsureLatest([](const std::string& s, float f) {
        SetStatus(s.rfind("Installing", 0) == 0 ? "Updating Roblox" + s.substr(17) : s, f);
    });
    if (r.ok && !r.fallback && !r.version.empty() && !before.empty() && r.version != before) {
        { std::lock_guard lk(g_mx); g_updatedVersion = r.version; }
        util::Log("background update: %s -> %s", before.c_str(), r.version.c_str());
        if (g_notify) PostMessageW(g_notify, kMsgUpdated, 0, 0);
    }
    SetStatus(r.ok ? "Up to date" : "Ready", 1.f);
}

static void Worker() {
    for (;;) {
        std::string job;
        {
            std::unique_lock lk(g_mx);
            g_cv.wait(lk, [] { return g_stop || !g_queue.empty(); });
            if (g_stop) return;
            job = g_queue.front(); g_queue.pop_front();
            if (job != kUpdateTag) g_error.clear();
        }
        g_busy = true;
        if (job == kUpdateTag) { g_updating = true; DoUpdateCheck(); g_updating = false; }
        else DoLaunch(job);
        {
            std::lock_guard lk(g_mx);
            g_busy = !g_queue.empty();
        }
    }
}

// Checks for a new Roblox release 20 s after start, then every 5 minutes.
static void Timer() {
    uint64_t next = GetTickCount64() + 20000;
    while (true) {
        { std::lock_guard lk(g_mx); if (g_stop) return; }
        if (GetTickCount64() >= next) {
            next = GetTickCount64() + 5 * 60 * 1000;
            bool on;
            { std::lock_guard lk(config::Mutex()); on = config::Get().autoUpdate; }
            if (on) QueueUpdateCheck();
        }
        Sleep(500);
    }
}

void Start(void* notifyHwnd) {
    g_notify = (HWND)notifyHwnd;
    g_thread = std::thread(Worker);
    g_timer = std::thread(Timer);
}

void Stop() {
    { std::lock_guard lk(g_mx); g_stop = true; }
    g_cv.notify_all();
    if (g_thread.joinable()) g_thread.join();
    if (g_timer.joinable()) g_timer.join();
}

void QueueUpdateCheck() {
    {
        std::lock_guard lk(g_mx);
        for (auto& q : g_queue) if (q == kUpdateTag) return;
        g_queue.push_back(kUpdateTag);
    }
    g_cv.notify_one();
}

bool Updating() { return g_updating; }
std::string LastUpdatedVersion() { std::lock_guard lk(g_mx); return g_updatedVersion; }

void Queue(const std::string& uri) {
    { std::lock_guard lk(g_mx); g_queue.push_back(uri); }
    g_busy = true;
    g_cv.notify_one();
}

bool Busy() { return g_busy; }

std::string Status(float* frac) {
    std::lock_guard lk(g_mx);
    if (frac) *frac = g_frac;
    return g_status;
}

std::string LastError() { std::lock_guard lk(g_mx); return g_error; }
void ClearError() { std::lock_guard lk(g_mx); g_error.clear(); }
uint64_t LastLaunchTick() { return g_lastLaunch; }

}
