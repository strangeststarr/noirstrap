#pragma once
#include <string>
#include <functional>
#include <filesystem>

namespace installer {

using StatusFn = std::function<void(const std::string& text, float frac)>; // frac < 0 = indeterminate

struct Result {
    bool ok = false;
    bool fallback = false;              // using another launcher's Roblox install
    std::filesystem::path versionDir;
    std::string version;                // version-xxxxxxxx
    std::string err;
};

// Makes sure the latest live Roblox client is installed in %LOCALAPPDATA%\Noirstrap\Versions.
Result EnsureLatest(const StatusFn& status);

// Cached result of the last EnsureLatest (or a scan of disk at startup).
Result Current();

// Deletes every installed version so the next launch reinstalls cleanly.
bool Wipe(std::string& err);

}

namespace installer {
bool WebView2Present();
bool EnsureWebView2(const StatusFn& status, const std::string& version);
void PretendWebView2Missing(bool on);   // test flag: exercise the WebView2 path on a PC that has it
}
