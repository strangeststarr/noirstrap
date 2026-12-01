#include "Installer.h"
#include "Http.h"
#include "Zip.h"
#include "Util.h"
#include <nlohmann/json.hpp>
#include <sstream>
#include <thread>
#include <atomic>
#include <mutex>
#include <map>
#include <algorithm>
#include <tlhelp32.h>

namespace installer {

static const char* kMirrors[] = {
    "https://setup.rbxcdn.com",
    "https://setup-aws.rbxcdn.com",
    "https://setup-ak.rbxcdn.com",
    "https://roblox-setup.cachefly.net",
    "https://s3.amazonaws.com/setup.roblox.com",
};

// Where each package from rbxPkgManifest.txt is extracted, relative to the version folder.
static const std::map<std::string, std::string> kPackageDirs = {
    {"RobloxApp.zip", ""},
    {"redist.zip", ""},
    {"shaders.zip", "shaders/"},
    {"ssl.zip", "ssl/"},
    {"WebView2.zip", ""},
    {"WebView2RuntimeInstaller.zip", "WebView2RuntimeInstaller/"},
    {"content-avatar.zip", "content/avatar/"},
    {"content-configs.zip", "content/configs/"},
    {"content-fonts.zip", "content/fonts/"},
    {"content-sky.zip", "content/sky/"},
    {"content-sounds.zip", "content/sounds/"},
    {"content-textures2.zip", "content/textures/"},
    {"content-models.zip", "content/models/"},
    {"content-platform-fonts.zip", "PlatformContent/pc/fonts/"},
    {"content-platform-dictionaries.zip", "PlatformContent/pc/shared_compression_dictionaries/"},
    {"content-terrain.zip", "PlatformContent/pc/terrain/"},
    {"content-textures3.zip", "PlatformContent/pc/textures/"},
    {"extracontent-luapackages.zip", "ExtraContent/LuaPackages/"},
    {"extracontent-translations.zip", "ExtraContent/translations/"},
    {"extracontent-models.zip", "ExtraContent/models/"},
    {"extracontent-textures.zip", "ExtraContent/textures/"},
    {"extracontent-places.zip", "ExtraContent/places/"},
};

// Where a package goes: the list above first. A package Roblox added since then is placed by
// Roblox's naming pattern (content-X -> content/X, content-platform-X -> PlatformContent/pc/X,
// extracontent-X -> ExtraContent/X). Anything else is left out rather than guessed into the
// main folder, where it could overwrite the game's own files.
static bool PackageDir(const std::string& name, std::string& dir, bool& guessed) {
    guessed = false;
    auto it = kPackageDirs.find(name);
    if (it != kPackageDirs.end()) { dir = it->second; return true; }
    std::string low = util::ToLower(name);
    if (low.size() < 5 || low.compare(low.size() - 4, 4, ".zip") != 0) return false;
    std::string stem = name.substr(0, name.size() - 4);
    auto after = [&](const char* prefix) { size_t n = strlen(prefix); return low.rfind(prefix, 0) == 0 && low.size() - 4 > n ? stem.substr(n) : std::string(); };
    std::string rest;
    if (!(rest = after("content-platform-")).empty()) dir = "PlatformContent/pc/" + rest + "/";
    else if (!(rest = after("extracontent-")).empty()) dir = "ExtraContent/" + rest + "/";
    else if (!(rest = after("content-")).empty()) dir = "content/" + rest + "/";
    else return false;
    if (rest.find("..") != std::string::npos || rest.find_first_of("/\:") != std::string::npos) return false;
    guessed = true;
    return true;
}

static const char* kAppSettings =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
    "<Settings>\r\n"
    "\t<ContentFolder>content</ContentFolder>\r\n"
    "\t<BaseUrl>http://www.roblox.com</BaseUrl>\r\n"
    "</Settings>\r\n";

static std::mutex g_mx;
static Result g_current;

static fs::path VersionsDir() { return util::AppDir() / L"Versions"; }

static bool IsComplete(const fs::path& dir) {
    std::error_code ec;
    return fs::exists(dir / L"RobloxPlayerBeta.exe", ec) && fs::exists(dir / L".noir_complete", ec);
}

// Newest RobloxPlayerBeta.exe from the official launcher / other bootstrappers.
static bool FindForeignInstall(Result& r) {
    fs::path lad = util::LocalAppData();
    std::vector<fs::path> roots = {
        lad / L"Roblox" / L"Versions",
        lad / L"Fishstrap" / L"Versions",
        lad / L"Bloxstrap" / L"Versions",
    };
    if (!util::Sandboxed()) roots.push_back(L"C:\\Program Files (x86)\\Roblox\\Versions");
    fs::file_time_type best{};
    bool found = false;
    std::error_code ec;
    for (auto& root : roots) {
        if (!fs::exists(root, ec)) continue;
        for (auto& e : fs::directory_iterator(root, ec)) {
            fs::path exe = e.path() / L"RobloxPlayerBeta.exe";
            if (!fs::exists(exe, ec)) continue;
            auto t = fs::last_write_time(exe, ec);
            if (!found || t > best) {
                best = t; found = true;
                r.versionDir = e.path();
                r.version = util::Narrow(e.path().filename().wstring());
            }
        }
    }
    return found;
}

static int GetFromMirrors(const std::string& file, std::string& out,
                          const std::function<void(uint64_t, uint64_t)>& prog = {}) {
    int last = 0;
    for (const char* m : kMirrors) {
        last = http::Get(std::string(m) + "/" + file, out, prog);
        if (last == 200) return 200;
    }
    return last;
}

struct Pkg { std::string name, md5; uint64_t csize = 0, usize = 0; };

// Folders of every running RobloxPlayerBeta.exe (lower-case) - never delete those.
static std::vector<std::wstring> RunningClientDirs() {
    std::vector<std::wstring> dirs;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe{ sizeof pe };
    if (snap != INVALID_HANDLE_VALUE && Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"RobloxPlayerBeta.exe") != 0) continue;
            if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID)) {
                wchar_t buf[MAX_PATH]; DWORD n = MAX_PATH;
                if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
                    std::wstring d = fs::path(buf).parent_path().wstring();
                    for (auto& c : d) c = towlower(c);
                    dirs.push_back(d);
                }
                CloseHandle(h);
            }
        } while (Process32NextW(snap, &pe));
    }
    if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
    return dirs;
}

static void CleanupOld(const std::string& keep) {
    std::error_code ec;
    auto running = RunningClientDirs();
    for (auto& e : fs::directory_iterator(VersionsDir(), ec)) {
        if (!e.is_directory()) continue;
        if (util::Narrow(e.path().filename().wstring()) == keep) continue;
        std::wstring d = e.path().wstring();
        for (auto& c : d) c = towlower(c);
        if (std::find(running.begin(), running.end(), d) != running.end()) continue; // still in use
        util::RemoveTree(e.path());
    }
}

static std::mutex g_installMx; // one install at a time (launch vs background update)

Result EnsureLatest(const StatusFn& status) {
    std::lock_guard installLock(g_installMx);
    Result r;
    std::error_code ec;
    fs::create_directories(VersionsDir(), ec);

    status("Checking for Roblox updates", -1);
    std::string body;
    int code = http::Get("https://clientsettings.roblox.com/v2/client-version/WindowsPlayer", body);
    std::string version;
    if (code == 200) {
        try { version = nlohmann::json::parse(body).value("clientVersionUpload", ""); } catch (...) {}
    }

    if (version.empty()) {
        util::Log("version check failed (HTTP %d)", code);
        // Offline: newest complete install of ours, then anyone else's
        for (auto& e : fs::directory_iterator(VersionsDir(), ec))
            if (IsComplete(e.path())) { r.ok = true; r.versionDir = e.path(); r.version = util::Narrow(e.path().filename().wstring()); }
        if (!r.ok && FindForeignInstall(r)) { r.ok = true; r.fallback = true; }
        if (!r.ok) r.err = "Couldn't reach Roblox's servers and no Roblox install was found.";
        std::lock_guard lk(g_mx); g_current = r; return r;
    }

    fs::path dir = VersionsDir() / util::Widen(version);
    r.version = version;
    r.versionDir = dir;

    if (IsComplete(dir)) {
        r.ok = true;
        CleanupOld(version);
        std::lock_guard lk(g_mx); g_current = r; return r;
    }

    status("Fetching package manifest", -1);
    std::string manifest;
    if (GetFromMirrors(version + "-rbxPkgManifest.txt", manifest) != 200) {
        r.err = "Couldn't download the Roblox package manifest.";
        if (FindForeignInstall(r)) { r.ok = true; r.fallback = true; }
        std::lock_guard lk(g_mx); g_current = r; return r;
    }

    std::vector<Pkg> pkgs;
    {
        std::istringstream ss(manifest);
        std::string line;
        std::vector<std::string> lines;
        while (std::getline(ss, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            lines.push_back(line);
        }
        // line 0 = "v0", then name / md5 / compressed / uncompressed
        for (size_t i = 1; i + 3 < lines.size(); i += 4) {
            Pkg p; p.name = lines[i]; p.md5 = util::ToLower(lines[i + 1]);
            p.csize = strtoull(lines[i + 2].c_str(), nullptr, 10);
            p.usize = strtoull(lines[i + 3].c_str(), nullptr, 10);
            if (p.name.size() > 4 && p.name.ends_with(".zip")) pkgs.push_back(p);
        }
    }
    if (pkgs.empty()) { r.err = "Package manifest was empty."; std::lock_guard lk(g_mx); g_current = r; return r; }

    // Skip the WebView2 runtime installer - Windows 11 ships the runtime already.
    std::erase_if(pkgs, [](const Pkg& p) { return p.name == "WebView2RuntimeInstaller.zip"; });

    uint64_t totalBytes = 0;
    for (auto& p : pkgs) totalBytes += p.csize;

    fs::path staging = VersionsDir() / (util::Widen(version) + L".staging");
    util::RemoveTree(staging);
    fs::create_directories(staging, ec);

    std::atomic<uint64_t> doneBytes{0};
    std::atomic<size_t> next{0};
    std::atomic<bool> failed{false};
    std::mutex errMx;
    std::string firstErr;
    std::atomic<int> finished{0};
    std::atomic<int> exited{0};

    auto worker = [&]() {
        struct OnExit { std::atomic<int>& e; ~OnExit() { ++e; } } guard{exited};
        for (;;) {
            size_t i = next.fetch_add(1);
            if (i >= pkgs.size() || failed) return;
            const Pkg& p = pkgs[i];
            std::string data;
            uint64_t counted = 0;
            bool ok = false;
            for (int attempt = 0; attempt < 3 && !ok; ++attempt) {
                doneBytes -= counted; counted = 0;
                int c = GetFromMirrors(version + "-" + p.name, data, [&](uint64_t d, uint64_t) {
                    doneBytes += d - counted; counted = d;
                });
                ok = c == 200 && util::Md5Hex(data.data(), data.size()) == p.md5;
                if (!ok) util::Log("package %s attempt %d failed (HTTP %d)", p.name.c_str(), attempt + 1, c);
            }
            if (!ok) {
                std::lock_guard lk(errMx);
                util::Log("download failed: %s", p.name.c_str());
                if (firstErr.empty()) firstErr = "Couldn't download Roblox. Check your internet connection and try again.";
                failed = true; return;
            }
            std::string sub; bool guessed = false;
            if (!PackageDir(p.name, sub, guessed)) { util::Log("unknown package %s skipped (no folder for it)", p.name.c_str()); ++finished; continue; }
            if (guessed) util::Log("new package %s: not in Noirstrap's list, placed in %s by its name", p.name.c_str(), sub.c_str());
            std::string zerr;
            if (!zip::ExtractAll(data, staging / util::Widen(sub), zerr)) {
                std::lock_guard lk(errMx);
                util::Log("extract failed (%s): %s", p.name.c_str(), zerr.c_str());
                if (firstErr.empty()) firstErr = "Couldn't unpack Roblox's files. Check you have ~1 GB free and try again.";
                failed = true; return;
            }
            ++finished;
        }
    };

    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) threads.emplace_back(worker);
    while (exited < (int)threads.size()) {
        char buf[128];
        snprintf(buf, sizeof buf, "Installing Roblox  %s / %s",
                 util::FormatBytes(doneBytes).c_str(), util::FormatBytes(totalBytes).c_str());
        status(buf, totalBytes ? std::min(1.0f, (float)doneBytes / (float)totalBytes) : -1.f);
        Sleep(100);
    }
    for (auto& t : threads) t.join();

    // health check before it's used: the game exe has to be there and look like an exe
    {
        std::error_code hec;
        fs::path exe = staging / L"RobloxPlayerBeta.exe";
        if (!fs::exists(exe, hec) || fs::file_size(exe, hec) < 1024 * 1024) {
            util::Log("install check failed: no RobloxPlayerBeta.exe in %s (Roblox may have changed its packages)", version.c_str());
            failed = true;
            if (firstErr.empty()) firstErr = "Roblox's files came out incomplete. Roblox may have changed how it's packaged; Noirstrap will need an update.";
        }
    }

    if (failed || finished < (int)pkgs.size()) {
        r.err = firstErr.empty() ? "Install did not complete." : firstErr;
        util::RemoveTree(staging);
        Result fb;
        if (FindForeignInstall(fb)) { fb.ok = true; fb.fallback = true; fb.err = r.err; r = fb; }
        std::lock_guard lk(g_mx); g_current = r; return r;
    }

    status("Finishing install", 1.f);
    util::WriteFileBytes(staging / L"AppSettings.xml", kAppSettings);
    util::WriteFileBytes(staging / L".noir_complete", version);
    util::RemoveTree(dir);
    fs::rename(staging, dir, ec);
    if (ec) { r.err = "Couldn't finalize install: " + ec.message(); std::lock_guard lk(g_mx); g_current = r; return r; }

    r.ok = true;
    CleanupOld(version);
    util::Log("installed %s", version.c_str());
    std::lock_guard lk(g_mx); g_current = r; return r;
}

Result Current() {
    std::lock_guard lk(g_mx);
    if (!g_current.ok && g_current.versionDir.empty()) {
        std::error_code ec;
        for (auto& e : fs::directory_iterator(VersionsDir(), ec))
            if (IsComplete(e.path())) {
                g_current.ok = true; g_current.versionDir = e.path();
                g_current.version = util::Narrow(e.path().filename().wstring());
            }
    }
    return g_current;
}

bool Wipe(std::string& err) {
    std::error_code ec;
    if (!util::RemoveTree(VersionsDir())) ec = std::make_error_code(std::errc::device_or_resource_busy);
    std::lock_guard lk(g_mx);
    g_current = {};
    if (ec) { err = "Some files are in use - close Roblox first."; return false; }
    return true;
}

}

namespace installer {

static bool g_pretendNoWebView2 = false;
void PretendWebView2Missing(bool on) { g_pretendNoWebView2 = on; }

bool WebView2Present() {
    if (g_pretendNoWebView2) return false;
    const std::wstring guid = L"{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";
    struct { HKEY root; std::wstring key; } spots[] = {
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\" + guid },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\EdgeUpdate\\Clients\\" + guid },
        { HKEY_CURRENT_USER,  L"Software\\Microsoft\\EdgeUpdate\\Clients\\" + guid },
    };
    for (auto& s : spots) {
        std::wstring pv;
        if (util::RegReadString(s.root, s.key, L"pv", pv) && !pv.empty() && pv != L"0.0.0.0") return true;
    }
    return false;
}

// Roblox's UI (login, menus) runs on Microsoft Edge WebView2. Windows 11 ships it; older
// Windows 10 installs may not, so install it from Roblox's own package the way their installer does.
bool EnsureWebView2(const StatusFn& status, const std::string& version) {
    if (WebView2Present()) return true;
    if (version.empty()) return false;
    status("Installing WebView2 (Roblox needs it)", -1);
    std::string zipData;
    if (GetFromMirrors(version + "-WebView2RuntimeInstaller.zip", zipData) != 200) {
        util::Log("webview2: download failed");
        return false;
    }
    fs::path tmp = util::AppDir() / L"webview2-setup";
    std::error_code ec;
    util::RemoveTree(tmp);
    std::string err;
    if (!zip::ExtractAll(zipData, tmp, err)) { util::Log("webview2: extract failed: %s", err.c_str()); return false; }
    fs::path exe;
    for (auto& e : fs::recursive_directory_iterator(tmp, ec))
        if (e.path().extension() == L".exe") { exe = e.path(); break; }
    if (exe.empty()) { util::Log("webview2: no installer in package"); util::RemoveTree(tmp); return false; }

    std::wstring cmd = L"\"" + exe.wstring() + L"\" /silent /install";
    STARTUPINFOW si{ sizeof si };
    PROCESS_INFORMATION pi{};
    bool ok = false;
    if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, tmp.c_str(), &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 5 * 60 * 1000);
        DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        util::Log("webview2: installer exited with %lu", code);
        ok = true;
    } else util::Log("webview2: couldn't start installer (%lu)", GetLastError());
    util::RemoveTree(tmp);
    return ok && (g_pretendNoWebView2 || WebView2Present());
}

}
