#pragma once
#include <string>
#include <cstdint>

namespace launcher {

constexpr unsigned kMsgUpdated = 0x8000 + 4;   // WM_APP+4 posted to the main window after a background update

void Start(void* notifyHwnd);
void Stop();

// Queue a launch. `uri` is a roblox-player:/roblox:// URI, or empty to open the Roblox app home.
void Queue(const std::string& uri);
void QueueUpdateCheck();

bool Busy();
bool Updating();                    // busy with a background update (not a launch)
std::string Status(float* frac);   // frac < 0 = indeterminate
std::string LastError();
void ClearError();
uint64_t LastLaunchTick();          // GetTickCount64() of the last successful launch (0 = never)
std::string LastUpdatedVersion();   // set when a background check installed a new release

}
