#pragma once
#include <windows.h>

// In-game shortcuts (overlay key, filter panel, music panel) through RegisterHotKey: Windows only
// tells Noirstrap about these exact combinations, nothing else that's typed. They're registered
// only while Roblox or a Noirstrap window is in front, so F8 / Alt+X / Alt+M work normally in
// every other app.
namespace hotkeys {

constexpr UINT WM_NOIR_HOTKEY = WM_APP + 3;   // wParam: what was pressed
enum : WPARAM { kOverlay = 1, kFilterPanel = 2, kMusicPanel = 3, kReplay = 4, kCrosshair = 5, kAfkPanel = 6, kTimerShow = 7, kTimerCycle = 8, kRejoin = 9 };

void Start(HWND target);        // main thread (the window's thread)
void Update();                  // main thread, a few times a second: follow focus + settings
bool OnHotKey(WPARAM id);       // WM_HOTKEY: true if it was one of ours (posts WM_NOIR_HOTKEY)
void Stop();

const char* KeyName(int vk);
const char* FilterComboName(int idx);
const char* MusicComboName(int idx);
const char* AfkComboName(int idx);

}
