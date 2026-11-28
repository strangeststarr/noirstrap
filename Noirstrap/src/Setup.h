#pragma once
#include <windows.h>
#include <filesystem>
#include <string>

// Noirstrap ships as one exe. The first time it runs from anywhere else (Downloads, Desktop,
// a Discord download...), it copies itself to %LOCALAPPDATA%\Noirstrap\Noirstrap.exe, adds
// Start menu + desktop shortcuts and an "Apps > Installed apps" entry, then relaunches from there.
//
// Running a newer Noirstrap.exe over an existing install updates it: the updater screen closes
// the old version (waiting for Roblox to close first, so no game is interrupted), swaps the exe
// and starts the new one. An older exe never overwrites a newer install.
namespace setup {

constexpr const char* kVersion = "2.5.2";

// The only official download. Empty until the GitHub page exists: the notice then says
// "the official GitHub page" without a link.
constexpr const char* kOfficialUrl = "https://github.com/strangeststarr/noirstrap";

std::filesystem::path InstalledExe();
bool RunningInstalledCopy();

// "1.9.0" from an exe's version resource; "" when it has none (builds before 1.9).
std::string FileVersion(const std::filesystem::path& exe);
// < 0 when a is older than b. "" counts as the oldest version.
int CompareVersions(const std::string& a, const std::string& b);

enum class Handover { None, Update, UseInstalled };
struct UpdatePlan {
    Handover what = Handover::None;
    std::string from, to;            // installed version -> this exe's version
    bool sameVersion = false;        // same number, different build
};
// Only for a copy that isn't the installed one, when an install already exists:
// Update = this exe is newer (or a different build of the same version),
// UseInstalled = the installed copy is newer, hand over to it untouched.
UpdatePlan PlanUpdate();

// Updater steps (worker thread).
DWORD RunningPid(HWND* wnd = nullptr);          // pid of the Noirstrap that's running now (0 = none)
bool CloseRunning(DWORD timeoutMs);             // asks it to quit; true once it's gone
bool PlaceExe(std::string& err);                // copies this exe over the installed one
bool LaunchInstalled(const std::wstring& args); // starts the installed copy

// Returns true when this process should exit because the installed copy was started instead.
// `args` is forwarded to the installed copy.
bool InstallAndRelaunch(const std::wstring& args);

// Desktop shortcut that starts a game through Noirstrap (icon: the game's, as .ico). Returns the .lnk.
bool MakeGameShortcut(const std::string& name, const std::string& playUri, const std::string& iconPngBytes, std::string& err);

// SHA-256 of this exe (hex), worked out once in the background. "" until it's ready.
std::string SelfHash();

// Keeps the uninstall entry / Start menu shortcut current (cheap, runs on every start).
void RefreshRegistration();
void RefreshIcons();       // after an update: make Explorer redraw the exe's and shortcuts' icons

// --uninstall: asks, then removes shortcuts, the uninstall entry, Roblox links, data and itself.
int Uninstall(bool quiet);

}
