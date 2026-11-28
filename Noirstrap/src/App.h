#pragma once
#include <windows.h>
struct ID3D11Device;

// Things the UI asks of the host window (implemented in main.cpp, main thread only).
namespace app {

extern HWND g_hwnd;
extern float g_dpi;               // UI scale (1.0 = 96 DPI)
extern bool  g_multiConflict;     // singleton was already owned when we enabled multi-instance

ID3D11Device* Device();           // for album-art textures
void Minimize();
void HideToTray();
void RequestExit();
void SetMultiInstance(bool on);

void OpenSettings();              // start menu -> full app
void LaunchFromStart();           // start menu -> launch, then tuck into the tray
void BackToStart();               // start menu error -> buttons again
void FinishSetup();               // first-run setup done -> start menu / settings
void OpenWhatsNew();              // release notes (from the start menu or Settings)
void CloseWhatsNew();             // back to where it was opened from
void ClosePanel();                // in-game filter panel
bool MusicPanelOpen();            // the big music panel is up
enum MusicAction { kMusicMinimize = 1, kMusicExpand = 2, kMusicCloseMini = 3 };
void RequestMusic(MusicAction a); // queued: runs on the main window's context after the current frame
bool StartLaunching();
HWND PanelGame();                 // the Roblox window an in-game panel was opened over (null otherwise)
void Restart();                   // quit and start again (after a restore)

}
