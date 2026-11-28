#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <array>

namespace sysmon {

struct RobloxProc {
    DWORD pid = 0;
    int   index = 0;          // 1-based instance number (launch order)
    HWND  hwnd = nullptr;
    std::string title;
    double ramMB = 0;
    double cpuPct = 0;
    double gpuPct = 0;
    bool  focused = false;
    bool  throttled = false;
    bool  eco = false;        // Windows efficiency mode (background client)
    DWORD priority = 0;
};

constexpr int kHistory = 90;

struct Snapshot {
    // CPU
    std::string cpuName;
    double cpuPct = 0;
    double cpuMHz = 0;
    double cpuTempC = -1;     // ACPI thermal zone; -1 = unavailable
    int    cores = 0;
    // Memory
    double ramUsedGB = 0, ramTotalGB = 0;
    // GPU
    std::string gpuName;
    double gpuPct = 0;
    double gpuTempC = -1;
    double gpuPowerW = -1;
    double gpuClockMHz = -1;
    double vramUsedGB = 0, vramTotalGB = 0;
    bool   nvml = false;
    // Roblox
    std::vector<RobloxProc> roblox;
    double robloxRamMB = 0;
    // Graphs (oldest -> newest)
    std::array<float, kHistory> cpuHist{}, gpuHist{}, ramHist{};
};

void Start();
void Stop();
Snapshot Get();
int RobloxCount();
int CachedCount();         // last 1 s sample, no syscalls

// Tell the monitor about a freshly started client so it gets the next instance number.
void NoteLaunched(DWORD pid);

// Per-instance actions
bool SetPriority(DWORD pid, DWORD prioClass);
bool Kill(DWORD pid);
// Lays every Roblox window out on the monitor the first one is on. 0 grid, 1 side by side,
// 2 main + side (client #1 big on the left, the rest stacked on the right). Returns how many moved.
int Arrange(int layout);
void Focus(HWND h);
bool TrimMemory(DWORD pid);
float GetVolume(DWORD pid);              // that client's own volume in the Windows mixer (-1 = no sound yet)
void SetVolume(DWORD pid, float v);

}
