#include "SysMonitor.h"
#include <dwmapi.h>
#include <cmath>
#include <algorithm>
#pragma comment(lib, "dwmapi.lib")
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include "Config.h"
#include "Util.h"
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <dxgi.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <map>
#include <set>
#include <algorithm>

namespace sysmon {

// ---------------------------------------------------------------- NVML (NVIDIA)
namespace nv {
typedef int (*FnInit)();
typedef int (*FnHandle)(unsigned, void**);
typedef int (*FnTemp)(void*, int, unsigned*);
struct Util_t { unsigned gpu, memory; };
typedef int (*FnUtil)(void*, Util_t*);
struct Mem_t { unsigned long long total, free, used; };
typedef int (*FnMem)(void*, Mem_t*);
typedef int (*FnPower)(void*, unsigned*);
typedef int (*FnName)(void*, char*, unsigned);
typedef int (*FnClock)(void*, int, unsigned*);

static HMODULE lib;
static void* dev;
static FnTemp temp; static FnUtil util; static FnMem mem; static FnPower power; static FnClock clock;
static std::string name;

static bool Init() {
    lib = LoadLibraryW(L"nvml.dll");
    if (!lib) lib = LoadLibraryW(L"C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll");
    if (!lib) return false;
    auto init = (FnInit)GetProcAddress(lib, "nvmlInit_v2");
    auto handle = (FnHandle)GetProcAddress(lib, "nvmlDeviceGetHandleByIndex_v2");
    temp = (FnTemp)GetProcAddress(lib, "nvmlDeviceGetTemperature");
    util = (FnUtil)GetProcAddress(lib, "nvmlDeviceGetUtilizationRates");
    mem = (FnMem)GetProcAddress(lib, "nvmlDeviceGetMemoryInfo");
    power = (FnPower)GetProcAddress(lib, "nvmlDeviceGetPowerUsage");
    clock = (FnClock)GetProcAddress(lib, "nvmlDeviceGetClockInfo");
    auto getName = (FnName)GetProcAddress(lib, "nvmlDeviceGetName");
    if (!init || !handle || init() != 0 || handle(0, &dev) != 0) { FreeLibrary(lib); lib = nullptr; return false; }
    char buf[96] = {};
    if (getName && getName(dev, buf, sizeof buf) == 0) name = buf;
    return true;
}
}

// ---------------------------------------------------------------- state
static std::thread g_thread;
static std::atomic<bool> g_run{false};
static std::mutex g_mx;
static Snapshot g_snap;
static std::atomic<int> g_robloxCount{0};

static std::map<DWORD, int> g_index;            // pid -> instance number
struct ProcTrack { HANDLE h = nullptr; ULONGLONG lastCpu = 0; DWORD prio = 0; bool throttled = false; bool eco = false; ULONGLONG lastTrim = 0; };
static std::map<DWORD, ProcTrack> g_track;

static ULONGLONG FtToU(const FILETIME& f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }

struct WinFind { DWORD pid; HWND best; };
static BOOL CALLBACK EnumWin(HWND h, LPARAM lp) {
    auto* f = (WinFind*)lp;
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != f->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    f->best = h;
    return FALSE;
}

static std::string ReadCpuName(double& baseMHz) {
    std::wstring n;
    util::RegReadString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", n);
    DWORD mhz = 0, sz = sizeof mhz;
    RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz", RRF_RT_REG_DWORD, nullptr, &mhz, &sz);
    baseMHz = mhz;
    std::string s = util::Narrow(n);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

static void DxgiInfo(std::string& name, double& vramGB) {
    IDXGIFactory1* f = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f))) return;
    IDXGIAdapter1* a = nullptr;
    SIZE_T best = 0;
    for (UINT i = 0; f->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d);
        if (!(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && d.DedicatedVideoMemory > best) {
            best = d.DedicatedVideoMemory;
            name = util::Narrow(d.Description);
        }
        a->Release();
    }
    f->Release();
    vramGB = best / double(1ull << 30);
}

struct Pdh {
    PDH_HQUERY q = nullptr;
    PDH_HCOUNTER gpuEng = nullptr, gpuMem = nullptr, thermal = nullptr, thermalK = nullptr, perf = nullptr;
    void Open() {
        Close();
        if (PdhOpenQueryW(nullptr, 0, &q) != ERROR_SUCCESS) { q = nullptr; return; }
        PdhAddEnglishCounterW(q, L"\\GPU Engine(*)\\Utilization Percentage", 0, &gpuEng);
        PdhAddEnglishCounterW(q, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &gpuMem);
        if (PdhAddEnglishCounterW(q, L"\\Thermal Zone Information(*)\\High Precision Temperature", 0, &thermal) != ERROR_SUCCESS) thermal = nullptr;
        if (!thermal && PdhAddEnglishCounterW(q, L"\\Thermal Zone Information(*)\\Temperature", 0, &thermalK) != ERROR_SUCCESS) thermalK = nullptr;
        if (PdhAddEnglishCounterW(q, L"\\Processor Information(_Total)\\% Processor Performance", 0, &perf) != ERROR_SUCCESS) perf = nullptr;
        PdhCollectQueryData(q);
    }
    void Close() { if (q) PdhCloseQuery(q); q = nullptr; gpuEng = gpuMem = thermal = thermalK = perf = nullptr; }

    // Returns instance name -> value for a wildcard counter
    template <class F> void ForEach(PDH_HCOUNTER c, F&& fn) {
        if (!c) return;
        DWORD bytes = 0, count = 0;
        if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr) != PDH_MORE_DATA) return;
        std::vector<BYTE> buf(bytes);
        auto* items = (PDH_FMT_COUNTERVALUE_ITEM_W*)buf.data();
        if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, items) != ERROR_SUCCESS) return;
        for (DWORD i = 0; i < count; ++i)
            if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA)
                fn(items[i].szName, items[i].FmtValue.doubleValue);
    }
};

static HANDLE OpenTracked(DWORD pid) {
    auto& t = g_track[pid];
    if (!t.h) t.h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_INFORMATION | PROCESS_SET_QUOTA, FALSE, pid);
    if (!t.h) t.h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    return t.h;
}

static void Loop() {
    SYSTEM_INFO si; GetSystemInfo(&si);
    int cores = (int)si.dwNumberOfProcessors;
    double baseMHz = 0;
    std::string cpuName = ReadCpuName(baseMHz);
    std::string gpuName; double vramTotal = 0;
    DxgiInfo(gpuName, vramTotal);
    bool haveNv = nv::Init();
    if (haveNv && !nv::name.empty()) gpuName = nv::name;

    Pdh pdh; pdh.Open();
    int pdhAge = 0;

    FILETIME pIdle{}, pKern{}, pUser{};
    GetSystemTimes(&pIdle, &pKern, &pUser);
    ULONGLONG lastWall = GetTickCount64();

    std::array<float, kHistory> cpuH{}, gpuH{}, ramH{};

    while (g_run) {
        Snapshot s;
        s.cpuName = cpuName; s.cores = cores; s.gpuName = gpuName; s.nvml = haveNv; s.vramTotalGB = vramTotal;

        // CPU total
        FILETIME idle, kern, user;
        GetSystemTimes(&idle, &kern, &user);
        ULONGLONG di = FtToU(idle) - FtToU(pIdle), dk = FtToU(kern) - FtToU(pKern), du = FtToU(user) - FtToU(pUser);
        pIdle = idle; pKern = kern; pUser = user;
        if (dk + du) s.cpuPct = std::clamp(100.0 * (double)(dk + du - di) / (double)(dk + du), 0.0, 100.0);
        ULONGLONG now = GetTickCount64();
        double wallMs = (double)std::max<ULONGLONG>(1, now - lastWall);
        lastWall = now;

        // RAM
        MEMORYSTATUSEX ms{ sizeof ms }; GlobalMemoryStatusEx(&ms);
        s.ramTotalGB = ms.ullTotalPhys / double(1ull << 30);
        s.ramUsedGB = (ms.ullTotalPhys - ms.ullAvailPhys) / double(1ull << 30);

        // PDH
        if (++pdhAge > 60) { pdh.Open(); pdhAge = 0; }
        std::map<DWORD, double> gpuByPid;
        double gpu3d = 0, vramUsed = 0;
        if (pdh.q && PdhCollectQueryData(pdh.q) == ERROR_SUCCESS) {
            std::map<std::wstring, double> perType;
            pdh.ForEach(pdh.gpuEng, [&](const wchar_t* inst, double v) {
                std::wstring n = inst;
                auto t = n.find(L"engtype_");
                std::wstring type = t == std::wstring::npos ? L"?" : n.substr(t + 8);
                perType[type] += v;
                if (type == L"3D") {
                    auto p = n.find(L"pid_");
                    if (p != std::wstring::npos) gpuByPid[(DWORD)_wtoi(n.c_str() + p + 4)] += v;
                }
            });
            for (auto& [k, v] : perType) gpu3d = std::max(gpu3d, v);
            pdh.ForEach(pdh.gpuMem, [&](const wchar_t*, double v) { vramUsed = std::max(vramUsed, v); });
            double tmax = -1;
            pdh.ForEach(pdh.thermal, [&](const wchar_t*, double v) { tmax = std::max(tmax, v / 10.0 - 273.15); });
            pdh.ForEach(pdh.thermalK, [&](const wchar_t*, double v) { tmax = std::max(tmax, v - 273.15); });
            if (tmax > 5 && tmax < 125) s.cpuTempC = tmax;
            if (pdh.perf) {
                PDH_FMT_COUNTERVALUE v;
                if (PdhGetFormattedCounterValue(pdh.perf, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) == ERROR_SUCCESS && baseMHz > 0)
                    s.cpuMHz = baseMHz * v.doubleValue / 100.0;
            }
        }
        s.gpuPct = std::clamp(gpu3d, 0.0, 100.0);
        s.vramUsedGB = vramUsed / double(1ull << 30);

        if (haveNv) {
            unsigned t = 0, p = 0, c = 0;
            nv::Util_t u{}; nv::Mem_t m{};
            if (nv::temp && nv::temp(nv::dev, 0, &t) == 0) s.gpuTempC = t;
            if (nv::util && nv::util(nv::dev, &u) == 0) s.gpuPct = u.gpu;
            if (nv::mem && nv::mem(nv::dev, &m) == 0) { s.vramUsedGB = m.used / double(1ull << 30); s.vramTotalGB = m.total / double(1ull << 30); }
            if (nv::power && nv::power(nv::dev, &p) == 0) s.gpuPowerW = p / 1000.0;
            if (nv::clock && nv::clock(nv::dev, 0, &c) == 0) s.gpuClockMHz = c;
        }

        // Roblox processes
        Config cfg;
        { std::lock_guard lk(config::Mutex()); cfg = config::Get(); }
        std::set<DWORD> alive;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W pe{ sizeof pe };
        if (snap != INVALID_HANDLE_VALUE && Process32FirstW(snap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, L"RobloxPlayerBeta.exe") == 0) alive.insert(pe.th32ProcessID);
            } while (Process32NextW(snap, &pe));
        }
        if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);

        for (auto it = g_track.begin(); it != g_track.end();) {
            if (!alive.count(it->first)) { if (it->second.h) CloseHandle(it->second.h); it = g_track.erase(it); }
            else ++it;
        }
        for (auto it = g_index.begin(); it != g_index.end();)
            it = alive.count(it->first) ? std::next(it) : g_index.erase(it);
        for (DWORD pid : alive) {
            if (g_index.count(pid)) continue;
            std::set<int> used; for (auto& [p, i] : g_index) used.insert(i);
            int n = 1; while (used.count(n)) ++n;
            g_index[pid] = n;
        }

        DWORD fgPid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &fgPid);
        DWORD wantPrio = cfg.priority == 2 ? HIGH_PRIORITY_CLASS : cfg.priority == 1 ? ABOVE_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS;
        bool throttle = cfg.backgroundThrottle && alive.size() >= 2;

        for (DWORD pid : alive) {
            RobloxProc rp; rp.pid = pid; rp.index = g_index[pid];
            HANDLE h = OpenTracked(pid);
            auto& tr = g_track[pid];
            if (h) {
                PROCESS_MEMORY_COUNTERS pmc{ sizeof pmc };
                if (GetProcessMemoryInfo(h, &pmc, sizeof pmc)) rp.ramMB = pmc.WorkingSetSize / double(1 << 20);
                FILETIME c, e, k, u;
                if (GetProcessTimes(h, &c, &e, &k, &u)) {
                    ULONGLONG cpu = FtToU(k) + FtToU(u);
                    if (tr.lastCpu) rp.cpuPct = std::clamp((cpu - tr.lastCpu) / 10000.0 / wallMs / cores * 100.0, 0.0, 100.0);
                    tr.lastCpu = cpu;
                }
                rp.priority = GetPriorityClass(h);
            }
            rp.gpuPct = std::min(100.0, gpuByPid[pid]);
            WinFind wf{ pid, nullptr };
            EnumWindows(EnumWin, (LPARAM)&wf);
            rp.hwnd = wf.best;
            rp.focused = pid == fgPid;

            if (rp.hwnd) {
                wchar_t t[256] = {}; GetWindowTextW(rp.hwnd, t, 256);
                rp.title = util::Narrow(t);
                if (cfg.renameWindows) {
                    std::wstring want = L"Roblox  #" + std::to_wstring(rp.index);
                    auto lab = cfg.games.labels.find(std::to_string(rp.index));
                    if (lab != cfg.games.labels.end() && !lab->second.empty()) want += L"  ·  " + util::Widen(lab->second);
                    if (want != t) SetWindowTextW(rp.hwnd, want.c_str());
                    rp.title = util::Narrow(want);
                }
            }

            // Background throttling: unfocused clients drop to below-normal and get their
            // working set trimmed every 30 s; the focused one keeps the user's priority.
            if (h) {
                if (throttle && !rp.focused) {
                    if (!tr.throttled) { SetPriorityClass(h, BELOW_NORMAL_PRIORITY_CLASS); tr.throttled = true; }
                    if (now - tr.lastTrim > 30000) { EmptyWorkingSet(h); tr.lastTrim = now; }
                } else if (tr.throttled) {
                    SetPriorityClass(h, wantPrio); tr.throttled = false;
                }
            }
            // Eco mode: Windows' efficiency mode (EcoQoS) for clients in the background, off for the one in front.
            if (h) {
                bool eco = cfg.games.ecoBackground && !rp.focused && alive.size() >= 1 && fgPid != 0;
                if (eco != tr.eco) {
                    PROCESS_POWER_THROTTLING_STATE pt{ PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_EXECUTION_SPEED,
                                                       eco ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0u };
                    if (SetProcessInformation(h, ProcessPowerThrottling, &pt, sizeof pt)) tr.eco = eco;
                    else tr.eco = eco;   // don't retry every second
                }
            }
            rp.throttled = tr.throttled;
            rp.eco = tr.eco;
            s.robloxRamMB += rp.ramMB;
            s.roblox.push_back(rp);
        }
        std::sort(s.roblox.begin(), s.roblox.end(), [](auto& a, auto& b) { return a.index < b.index; });

        auto push = [](std::array<float, kHistory>& a, float v) { std::rotate(a.begin(), a.begin() + 1, a.end()); a.back() = v; };
        push(cpuH, (float)s.cpuPct); push(gpuH, (float)s.gpuPct);
        push(ramH, s.ramTotalGB > 0 ? (float)(100.0 * s.ramUsedGB / s.ramTotalGB) : 0.f);
        s.cpuHist = cpuH; s.gpuHist = gpuH; s.ramHist = ramH;

        g_robloxCount = (int)alive.size();
        { std::lock_guard lk(g_mx); g_snap = std::move(s); }

        for (int i = 0; i < 10 && g_run; ++i) Sleep(100);
    }
    pdh.Close();
    for (auto& [p, t] : g_track) if (t.h) CloseHandle(t.h);
    g_track.clear();
}

void Start() { g_run = true; g_thread = std::thread(Loop); }
void Stop() { g_run = false; if (g_thread.joinable()) g_thread.join(); }
Snapshot Get() { std::lock_guard lk(g_mx); return g_snap; }

int RobloxCount() {
    // Fresh count (not the 1 s sample) so the launcher sees clients that just exited
    int n = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe{ sizeof pe };
    if (snap != INVALID_HANDLE_VALUE && Process32FirstW(snap, &pe))
        do { if (_wcsicmp(pe.szExeFile, L"RobloxPlayerBeta.exe") == 0) ++n; } while (Process32NextW(snap, &pe));
    if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
    return n;
}

int CachedCount() { return g_robloxCount; }

int Arrange(int layout) {
    std::vector<RobloxProc> v;
    for (auto& r : Get().roblox) if (r.hwnd && IsWindow(r.hwnd)) v.push_back(r);
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.index < b.index; });
    MONITORINFO mi{ sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(v[0].hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    RECT wa = mi.rcWork;
    const int n = (int)v.size(), W = wa.right - wa.left, H = wa.bottom - wa.top;
    std::vector<RECT> slots;
    auto add = [&](int x, int y, int w, int h) { slots.push_back({ wa.left + x, wa.top + y, wa.left + x + w, wa.top + y + h }); };
    if (n == 1) add(W / 8, H / 8, W * 3 / 4, H * 3 / 4);
    else if (layout == 1) {
        for (int i = 0; i < n; ++i) add(W * i / n, 0, W * (i + 1) / n - W * i / n, H);
    } else if (layout == 2) {
        int mainW = W * 2 / 3;
        add(0, 0, mainW, H);
        for (int i = 1; i < n; ++i) add(mainW, H * (i - 1) / (n - 1), W - mainW, H * i / (n - 1) - H * (i - 1) / (n - 1));
    } else {
        int cols = (int)std::ceil(std::sqrt((double)n)), rows = (n + cols - 1) / cols;
        for (int i = 0; i < n; ++i) {
            int c = i % cols, r = i / cols;
            add(W * c / cols, H * r / rows, W * (c + 1) / cols - W * c / cols, H * (r + 1) / rows - H * r / rows);
        }
    }
    int moved = 0;
    for (int i = 0; i < n; ++i) {
        HWND h = v[i].hwnd;
        if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_RESTORE);
        // The window rect includes invisible resize borders; size it so the visible frame fills the slot.
        RECT wr{}, fr{};
        GetWindowRect(h, &wr);
        if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &fr, sizeof fr))) fr = wr;
        RECT s = slots[i];
        s.left -= fr.left - wr.left; s.top -= fr.top - wr.top; s.right += wr.right - fr.right; s.bottom += wr.bottom - fr.bottom;
        if (SetWindowPos(h, nullptr, s.left, s.top, s.right - s.left, s.bottom - s.top, SWP_NOZORDER | SWP_NOACTIVATE)) ++moved;
    }
    util::Log("arrange: layout %d, %d windows", layout, moved);
    return moved;
}

void NoteLaunched(DWORD pid) { util::Log("tracking new client %lu", pid); }

bool SetPriority(DWORD pid, DWORD prio) {
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!h) return false;
    BOOL ok = SetPriorityClass(h, prio);
    CloseHandle(h);
    return ok != 0;
}

bool Kill(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!h) return false;
    BOOL ok = TerminateProcess(h, 0);
    CloseHandle(h);
    return ok != 0;
}

void Focus(HWND h) {
    if (!h) return;
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    // Called from a click in Noirstrap, so Windows lets us hand the focus over (no fake key presses).
    SetForegroundWindow(h);
}

bool TrimMemory(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_SET_QUOTA | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    BOOL ok = EmptyWorkingSet(h);
    CloseHandle(h);
    return ok != 0;
}

// ---- per-client volume (Windows mixer session of that process)
template <class F> static void ForSessions(DWORD pid, F&& fn) {
    IMMDeviceEnumerator* en = nullptr; IMMDevice* dev = nullptr; IAudioSessionManager2* mgr = nullptr; IAudioSessionEnumerator* se = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) &&
        SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) &&
        SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) &&
        SUCCEEDED(mgr->GetSessionEnumerator(&se))) {
        int n = 0; se->GetCount(&n);
        for (int i = 0; i < n; ++i) {
            IAudioSessionControl* c = nullptr; IAudioSessionControl2* c2 = nullptr;
            if (FAILED(se->GetSession(i, &c))) continue;
            if (SUCCEEDED(c->QueryInterface(IID_PPV_ARGS(&c2)))) {
                DWORD p = 0;
                if (SUCCEEDED(c2->GetProcessId(&p)) && p == pid) {
                    ISimpleAudioVolume* v = nullptr;
                    if (SUCCEEDED(c->QueryInterface(IID_PPV_ARGS(&v)))) { fn(v); v->Release(); }
                }
                c2->Release();
            }
            c->Release();
        }
    }
    if (se) se->Release(); if (mgr) mgr->Release(); if (dev) dev->Release(); if (en) en->Release();
}

float GetVolume(DWORD pid) {
    float r = -1;
    ForSessions(pid, [&](ISimpleAudioVolume* v) { float x = 0; BOOL m = FALSE; v->GetMasterVolume(&x); v->GetMute(&m); r = m ? 0.f : x; });
    return r;
}

void SetVolume(DWORD pid, float vol) {
    ForSessions(pid, [&](ISimpleAudioVolume* v) { v->SetMute(FALSE, nullptr); v->SetMasterVolume(std::clamp(vol, 0.f, 1.f), nullptr); });
}

}
