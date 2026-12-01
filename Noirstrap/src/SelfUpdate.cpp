#include "SelfUpdate.h"
#include "Setup.h"
#include "Config.h"
#include "SysMonitor.h"
#include "Http.h"
#include "Card.h"
#include "Lang.h"
#include "Util.h"
#include <nlohmann/json.hpp>
#include <windows.h>
#include <bcrypt.h>
#include <thread>
#include <atomic>
#include <mutex>
#include <regex>

namespace selfupdate {

namespace fs = std::filesystem;
using json = nlohmann::json;

static const char* kApi = "https://api.github.com/repos/strangeststarr/noirstrap/releases/latest";
static const char* kDownloads = "https://github.com/strangeststarr/noirstrap/releases/download/";
static const uint64_t kEvery = 6ull * 3600 * 1000;      // check every 6 hours

static std::thread g_thread;
static std::atomic<bool> g_run{ false }, g_installNow{ false };
static HANDLE g_wake = nullptr;
static std::function<bool()> g_windowUp;
static std::mutex g_mx;
static State g_state = State::Idle;
static std::string g_latest, g_msg;
static fs::path g_file;                                 // the verified download
static std::atomic<float> g_progress{ 0 };
static std::string g_current = setup::kVersion;        // the test pretends to be older

static void Set(State s, const std::string& msg) { std::lock_guard lk(g_mx); g_state = s; g_msg = msg; }
State GetState() { std::lock_guard lk(g_mx); return g_state; }
std::string Latest() { std::lock_guard lk(g_mx); return g_latest; }
std::string Message() { std::lock_guard lk(g_mx); return g_msg; }
float Progress() { return g_progress; }
void CheckNow() { if (g_wake) SetEvent(g_wake); }
void InstallNow() { g_installNow = true; CheckNow(); }

static std::string Sha256(const std::string& data) {
    BYTE out[32]{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)data.data(), (ULONG)data.size(), out, 32) != 0) return {};
    std::string hex; char b[3];
    for (BYTE x : out) { snprintf(b, sizeof b, "%02x", x); hex += b; }
    return hex;
}

static fs::path Folder() { return util::AppDir() / L"Updates"; }

// Downloads left from earlier updates (this version or older) aren't needed any more.
static void Tidy() {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(Folder(), ec))
        if (e.path().extension() == L".exe" && setup::CompareVersions(setup::FileVersion(e.path()), g_current) <= 0) fs::remove(e.path(), ec);
}

// One check: ask GitHub, download + verify if newer. Leaves the state at UpToDate / Ready / Error.
static void Check() {
    Set(State::Checking, lang::T("Checking GitHub for a new version"));
    std::string body;
    int code = http::Get(kApi, body);
    if (code != 200) { Set(State::Error, code ? "GitHub answered " + std::to_string(code) : lang::T("Couldn't reach GitHub")); return; }
    std::string tag, url, digest; uint64_t size = 0;
    try {
        auto j = json::parse(body);
        tag = j.value("tag_name", "");
        for (auto& a : j["assets"]) if (a.value("name", "") == "Noirstrap.exe") {
            url = a.value("browser_download_url", "");
            size = a.value("size", 0ull);
            digest = a.value("digest", "");               // "sha256:<hex>", worked out by GitHub itself
        }
        if (digest.rfind("sha256:", 0) == 0) digest = digest.substr(7);
        else {                                            // older releases: the fingerprint in the notes
            std::smatch m; std::string notes = j.value("body", "");
            if (std::regex_search(notes, m, std::regex("\\b[0-9a-fA-F]{64}\\b"))) digest = m.str();
        }
    } catch (...) { Set(State::Error, lang::T("GitHub's answer didn't make sense")); return; }
    std::string ver = tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
    { std::lock_guard lk(g_mx); g_latest = ver; }
    if (ver.empty() || setup::CompareVersions(ver, g_current) <= 0) {
        Set(State::UpToDate, lang::T("You're on the latest version"));
        return;
    }
    // only ever this repository's own release files, only with a fingerprint to check against
    if (url.rfind(kDownloads, 0) != 0 || digest.size() != 64 || !size || size > 64ull * 1024 * 1024) {
        Set(State::Error, lang::T("The new release has no file Noirstrap can check, update by hand"));
        util::Log("self-update: %s has no usable Noirstrap.exe (url %s, digest %zu chars)", tag.c_str(), url.c_str(), digest.size());
        return;
    }
    fs::path out = Folder() / util::Widen("Noirstrap-" + ver + ".exe");
    std::error_code ec;
    if (fs::exists(out, ec)) {                            // downloaded earlier: check it again and reuse it
        std::string have;
        if (util::ReadFileBytes(out, have) && Sha256(have) == util::ToLower(digest)) {
            { std::lock_guard lk(g_mx); g_file = out; }
            Set(State::Ready, lang::T("Ready to install"));
            return;
        }
        fs::remove(out, ec);
    }
    Set(State::Downloading, lang::T("Downloading the new version"));
    g_progress = 0;
    std::string data;
    code = http::Get(url, data, [](uint64_t d, uint64_t t) { if (t) g_progress = (float)d / t; });
    if (code != 200 || data.size() != size) { Set(State::Error, lang::T("The download didn't finish, trying again later")); return; }
    if (Sha256(data) != util::ToLower(digest)) {
        Set(State::Error, lang::T("The download didn't match GitHub's fingerprint, so it was thrown away"));
        util::Log("self-update: SHA-256 mismatch for %s, discarded", tag.c_str());
        return;
    }
    util::MakeDirs(Folder());
    if (!util::WriteFileBytes(out, data)) { Set(State::Error, lang::T("Couldn't save the download")); return; }
    if (setup::FileVersion(out) != ver) {                 // the exe must say it's the version it claims to be
        fs::remove(out, ec);
        Set(State::Error, lang::T("The download isn't the version it should be, so it was thrown away"));
        return;
    }
    util::Log("self-update: %s downloaded and verified", ver.c_str());
    { std::lock_guard lk(g_mx); g_file = out; }
    Set(State::Ready, lang::T("Ready to install"));
    card::Spec s; s.kind = card::kInfo;
    s.title = lang::T("Noirstrap update ready");
    s.body = ver + "  ·  " + lang::T("installs once Roblox is closed");
    s.seconds = 6;
    card::Show(s);
}

// Hands over to the downloaded exe: it's the normal updater (waits for Roblox, swaps, restarts us).
static bool Run(bool silent) {
    fs::path f; { std::lock_guard lk(g_mx); f = g_file; }
    std::error_code ec;
    if (f.empty() || !fs::exists(f, ec)) return false;
    std::wstring cmd = L"\"" + f.wstring() + L"\"" + (silent ? L" --silent-update" : L"");
    STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(f.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, f.parent_path().c_str(), &si, &pi)) {
        util::Log("self-update: couldn't start the updater (%lu)", GetLastError());
        return false;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    util::Log("self-update: handed over to %s%s", util::Narrow(f.filename().wstring()).c_str(), silent ? " (in the background)" : "");
    return true;
}

static void Loop() {
    for (int i = 0; i < 300 && g_run; ++i) if (WaitForSingleObject(g_wake, 100) == WAIT_OBJECT_0) break;   // 30 s after start
    Tidy();
    uint64_t next = 0;
    bool handed = false;
    while (g_run) {
        bool on; { std::lock_guard lk(config::Mutex()); on = config::Get().selfUpdate; }
        State st = GetState();
        bool manual = g_installNow.exchange(false);
        if ((on || manual) && st != State::Ready && GetTickCount64() >= next) { Check(); next = GetTickCount64() + kEvery; st = GetState(); }
        else if (manual && st != State::Ready) { Check(); st = GetState(); }
        if (st == State::Ready && !handed) {
            if (manual) handed = Run(false);
            else if (on && sysmon::RobloxCount() == 0 && !(g_windowUp && g_windowUp())) handed = Run(true);
        }
        if (st == State::Error) next = std::min<uint64_t>(next, GetTickCount64() + 30ull * 60 * 1000);   // retry in 30 min
        WaitForSingleObject(g_wake, 5000);
    }
}

void Start(std::function<bool()> windowUp) {
    if (g_run) return;
    if (util::Sandboxed() || !setup::RunningInstalledCopy()) { Set(State::Idle, lang::T("Only the installed copy updates itself")); return; }
    g_windowUp = std::move(windowUp);
    if (!g_wake) g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_run = true;
    g_thread = std::thread(Loop);
}

void Stop() {
    g_run = false;
    if (g_wake) SetEvent(g_wake);
    if (g_thread.joinable()) g_thread.join();
}

}

namespace selfupdate {
// --selfupdate-test: act as version 0.0.0, check GitHub, download and verify the latest release
// into the (sandboxed) Updates folder. Doesn't install anything.
void Test() {
    g_current = "0.0.0";
    Check();
    std::lock_guard lk(g_mx);
    util::Log("selfupdate-test: state=%d latest=%s msg=%s file=%s", (int)g_state, g_latest.c_str(), g_msg.c_str(), util::Narrow(g_file.wstring()).c_str());
}
}
