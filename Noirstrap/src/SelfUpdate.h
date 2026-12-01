#pragma once
#include <string>
#include <functional>

// Noirstrap keeps itself up to date from its own GitHub releases (strangeststarr/noirstrap):
// every few hours it asks GitHub for the latest release, and if it's newer it downloads
// Noirstrap.exe, checks its SHA-256 against the one GitHub lists for that file, and checks the
// version inside the exe. Then it runs that exe, which is the normal updater: it waits until
// every Roblox client is closed, swaps the exe and starts the new version in the tray.
// It only installs by itself while no Roblox is open and the Noirstrap window isn't up;
// otherwise "Update now" in Settings does it.
namespace selfupdate {

enum class State { Idle, Checking, UpToDate, Downloading, Ready, Error };

void Start(std::function<bool()> windowUp);   // windowUp: is the settings window on screen
void Stop();
void CheckNow();
void InstallNow();                            // Ready: run the updater (with its window)
State GetState();
std::string Latest();                         // "2.5.4" once known
std::string Message();                        // one line for Settings
float Progress();                             // Downloading: 0..1
void Test();                                  // --selfupdate-test

}
