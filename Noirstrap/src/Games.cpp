#include "Games.h"
#include "Card.h"
#include "SysMonitor.h"
#include "Launcher.h"
#include "Http.h"
#include "Lang.h"
#include "Util.h"
#include <nlohmann/json.hpp>
#include <shlobj.h>
#include <thread>
#include <atomic>
#include <mutex>
#include <map>
#include <set>
#include <deque>
#include <ctime>
#include <algorithm>
#include <memory>

using nlohmann::json;

namespace games {

static std::thread g_thread;
static std::atomic<bool> g_run{false};
static std::mutex g_mx;                 // guards everything below that the UI reads

// ---------------------------------------------------------------- per-client state
struct Track {
    Client c;
    fs::path log;
    uint64_t offset = 0;
    std::string partial;
    bool live = false;                  // past the catch-up read: events are real-time
    std::string pendingJoin;            // job id of a join whose card hasn't been shown yet
    int64_t lostAt = 0;
    std::string lostReason;
    std::shared_ptr<void> proc;         // kept open so the exit code can be read once it's gone
    int64_t joinHintAt = 0;             // first sign in the log that it was getting into a game
    bool joinSeen = false, warned = false;
};
static std::map<DWORD, Track> g_tracks;
static std::set<fs::path> g_claimed;
static DWORD g_lastFocus = 0;

static std::map<uint64_t, Info> g_info;
static std::map<std::string, Server> g_server;
static std::map<uint64_t, uint64_t> g_placeToUniverse;
static std::deque<uint64_t> g_wantInfo;
static std::deque<std::string> g_wantServer;

// ---------------------------------------------------------------- history
static std::map<uint64_t, Played> g_hist;
static std::map<uint64_t, int64_t> g_accounted;               // universe -> time counted up to (for its lastJob)
static std::map<int64_t, std::map<uint64_t, int64_t>> g_days;  // local day index -> universe -> seconds
static bool g_histDirty = false;
static uint64_t g_histSavedAt = 0;

// ---------------------------------------------------------------- reconnect
static std::atomic<bool> g_reconnectCancel{false};
static std::deque<int64_t> g_reconnects;    // times of recent automatic rejoins (rate limit)

static int64_t Now() { return (int64_t)time(nullptr); }
static int64_t DayIndex(int64_t unix) {
    // local calendar day
    time_t t = (time_t)unix; tm lt{}; localtime_s(&lt, &t);
    lt.tm_hour = 12; lt.tm_min = lt.tm_sec = 0;
    return (int64_t)mktime(&lt) / 86400;
}

static fs::path HistPath() { return util::AppDir() / L"history.json"; }

static void LoadHistory() {
    std::string s;
    if (!util::ReadFileBytes(HistPath(), s)) return;
    try {
        json j = json::parse(s);
        json list = j.value("games", json::array());
        for (auto& e : list) {
            Played p;
            p.universeId = e.value("universe", 0ULL); p.placeId = e.value("place", 0ULL);
            p.name = e.value("name", ""); p.creator = e.value("creator", ""); p.icon = e.value("icon", "");
            p.lastPlayed = e.value("last", 0LL); p.seconds = e.value("seconds", 0LL); p.sessions = e.value("sessions", 0);
            p.favorite = e.value("favorite", false); p.lastJob = e.value("job", "");
            if (!p.universeId) continue;
            g_hist[p.universeId] = p;
            g_accounted[p.universeId] = e.value("accounted", 0LL);
        }
        json days = j.value("days", json::object());   // keep it alive while iterating its items
        for (auto& [day, m] : days.items())
            for (auto& [u, sec] : m.items()) g_days[std::stoll(day)][std::stoull(u)] = sec.get<int64_t>();
    } catch (const std::exception& e) { util::Log("history.json unreadable: %s", e.what()); }
}

static void SaveHistory() {
    json j; j["games"] = json::array();
    for (auto& [u, p] : g_hist)
        j["games"].push_back({ { "universe", u }, { "place", p.placeId }, { "name", p.name }, { "creator", p.creator },
                               { "icon", p.icon }, { "last", p.lastPlayed }, { "seconds", p.seconds }, { "sessions", p.sessions },
                               { "favorite", p.favorite }, { "job", p.lastJob }, { "accounted", g_accounted[u] } });
    int64_t keepFrom = DayIndex(Now()) - 20;
    json days = json::object();
    for (auto& [d, m] : g_days) {
        if (d < keepFrom) continue;
        json o = json::object();
        for (auto& [u, sec] : m) o[std::to_string(u)] = sec;
        days[std::to_string(d)] = o;
    }
    j["days"] = days;
    util::WriteFileBytes(HistPath(), j.dump());
    g_histDirty = false;
    g_histSavedAt = GetTickCount64();
}

// ---------------------------------------------------------------- log files
static int64_t FileTimeToUnix(const FILETIME& ft) {
    ULARGE_INTEGER u{ ft.dwLowDateTime, ft.dwHighDateTime };
    return (int64_t)(u.QuadPart / 10000000ULL) - 11644473600LL;
}

static fs::path LogsDir() {
    // Roblox always logs to the real %LOCALAPPDATA%, even when Noirstrap runs in --sandbox.
    PWSTR p = nullptr; fs::path r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    return r / L"Roblox" / L"logs";
}

// "0.748.0.7481526_20261126T220716Z_Player_E2654_last.log" -> unix time of 2026-11-26 22:07:16 UTC
static int64_t LogNameTime(const std::wstring& name) {
    auto t = name.find(L'T');
    while (t != std::wstring::npos) {
        if (t >= 8 && t + 7 < name.size() && name[t + 7] == L'Z') {
            std::wstring d = name.substr(t - 8, 8), h = name.substr(t + 1, 6);
            bool digits = true;
            for (wchar_t c : d + h) if (!iswdigit(c)) digits = false;
            if (digits) {
                SYSTEMTIME st{};
                st.wYear = (WORD)std::stoi(d.substr(0, 4)); st.wMonth = (WORD)std::stoi(d.substr(4, 2)); st.wDay = (WORD)std::stoi(d.substr(6, 2));
                st.wHour = (WORD)std::stoi(h.substr(0, 2)); st.wMinute = (WORD)std::stoi(h.substr(2, 2)); st.wSecond = (WORD)std::stoi(h.substr(4, 2));
                FILETIME ft; SystemTimeToFileTime(&st, &ft);
                return FileTimeToUnix(ft);
            }
        }
        t = name.find(L'T', t + 1);
    }
    return 0;
}

static int64_t ProcessStart(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0;
    FILETIME c, e, k, u; int64_t r = 0;
    if (GetProcessTimes(h, &c, &e, &k, &u)) r = FileTimeToUnix(c);
    CloseHandle(h);
    return r;
}

static int64_t FileCreated(const fs::path& p) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return 0;
    return FileTimeToUnix(d.ftCreationTime);
}

// The client's log: the one created within 90 s of the process. First by Roblox's usual name
// ("..._Player_..._last.log", time in the name); if Roblox ever renames them, any .log by the
// time Windows says it was created.
static fs::path FindLogFor(int64_t started) {
    std::error_code ec;
    for (int pass = 0; pass < 2; ++pass) {
        fs::path best; int64_t bestDiff = 90;   // must be within 90 s of the process start
        for (auto& e : fs::directory_iterator(LogsDir(), ec)) {
            std::wstring n = e.path().filename().wstring(), low = n;
            for (auto& ch : low) ch = towlower(ch);
            if (low.find(L"crashhandler") != std::wstring::npos || low.find(L"studio") != std::wstring::npos ||
                low.find(L"install") != std::wstring::npos || low.find(L"bootstrap") != std::wstring::npos) continue;
            if (pass == 0 && n.find(L"_Player_") == std::wstring::npos) continue;
            if (pass == 1 && e.path().extension() != L".log") continue;
            if (g_claimed.count(e.path())) continue;
            int64_t t = pass == 0 ? LogNameTime(n) : 0;
            if (!t) t = FileCreated(e.path());
            if (!t) continue;
            int64_t diff = t - started;
            if (diff < -5) continue;
            if (diff < bestDiff) { bestDiff = diff; best = e.path(); }
        }
        if (!best.empty()) {
            if (pass == 1) util::Log("game: found the client's log by its file time (%s), Roblox may have renamed its logs", util::Narrow(best.filename().wstring()).c_str());
            return best;
        }
    }
    return {};
}

// Log lines start with "2026-11-26T22:07:44.717Z," (UTC).
static int64_t LineTime(const std::string& line) {
    if (line.size() < 20 || line[4] != '-' || line[10] != 'T' || line[19] != '.') return Now();
    SYSTEMTIME st{};
    st.wYear = (WORD)atoi(line.substr(0, 4).c_str()); st.wMonth = (WORD)atoi(line.substr(5, 2).c_str());
    st.wDay = (WORD)atoi(line.substr(8, 2).c_str()); st.wHour = (WORD)atoi(line.substr(11, 2).c_str());
    st.wMinute = (WORD)atoi(line.substr(14, 2).c_str()); st.wSecond = (WORD)atoi(line.substr(17, 2).c_str());
    FILETIME ft;
    if (!SystemTimeToFileTime(&st, &ft)) return Now();
    return FileTimeToUnix(ft);
}

// ---------------------------------------------------------------- reading the log
// These lines are Roblox's own debug output, not a promise: Roblox can reword them in any update.
// So nothing below depends on one exact sentence. Each event has a few wordings it accepts
// (case doesn't matter), and the values are picked out by shape (a server id looks like a GUID,
// an address like 1.2.3.4) rather than by their exact position in the line.
static std::string Lower(const std::string& s) { std::string r = s; for (auto& ch : r) ch = (char)tolower((unsigned char)ch); return r; }
static bool HasAny(const std::string& low, std::initializer_list<const char*> words) {
    for (auto w : words) if (low.find(w) != std::string::npos) return true;
    return false;
}
// first GUID (8-4-4-4-12 hex) in the line
static std::string FindGuid(const std::string& s) {
    static const int seg[] = { 8, 4, 4, 4, 12 };
    for (size_t i = 0; i + 36 <= s.size(); ++i) {
        size_t p = i; bool ok = true;
        for (int k = 0; k < 5 && ok; ++k) {
            for (int n = 0; n < seg[k]; ++n, ++p) if (!isxdigit((unsigned char)s[p])) { ok = false; break; }
            if (ok && k < 4) { if (s[p] != '-') ok = false; else ++p; }
        }
        if (ok && (i == 0 || !isxdigit((unsigned char)s[i - 1]))) return s.substr(i, 36);
    }
    return {};
}
// the number right after any of the keys ("place 123", "placeid:123", "\"placeId\":123", "placeid=123")
static uint64_t NumberAfter(const std::string& low, std::initializer_list<const char*> keys) {
    for (auto k : keys) {
        size_t p = low.find(k);
        while (p != std::string::npos) {
            size_t i = p + strlen(k);
            while (i < low.size() && i < p + strlen(k) + 3 && (low[i] == ' ' || low[i] == ':' || low[i] == '=' || low[i] == '"')) ++i;
            if (i < low.size() && isdigit((unsigned char)low[i])) return strtoull(low.c_str() + i, nullptr, 10);
            p = low.find(k, p + 1);
        }
    }
    return 0;
}
// first IPv4 address at or after `from`
static std::string FindIp(const std::string& s, size_t from = 0) {
    for (size_t i = from; i < s.size(); ++i) {
        if (!isdigit((unsigned char)s[i]) || (i > 0 && (isdigit((unsigned char)s[i - 1]) || s[i - 1] == '.'))) continue;
        size_t p = i; int parts = 0;
        while (parts < 4) {
            size_t d = p; while (p < s.size() && isdigit((unsigned char)s[p]) && p - d < 3) ++p;
            if (p == d) break;
            ++parts;
            if (parts < 4) { if (p < s.size() && s[p] == '.') ++p; else break; }
        }
        if (parts == 4 && (p >= s.size() || !isdigit((unsigned char)s[p]))) return s.substr(i, p - i);
    }
    return {};
}

enum class Ev { None, Join, Server, Leave, Lost };

static void MarkJoined(Track& t, const std::string& line, const std::string& job, uint64_t place) {
    Client& g = t.c;
    g.jobId = job;
    g.placeId = place;
    g.universeId = 0;
    g.serverIp.clear();
    g.inGame = true;
    g.joinedAt = LineTime(line);
    t.lostAt = 0; t.lostReason.clear();
    t.joinSeen = true;
}

static Ev ParseLine(Track& t, const std::string& line) {
    Client& g = t.c;
    std::string low = Lower(line);
    // signs that a game is being joined that don't depend on the join line itself (for the "Roblox
    // changed its logs" warning below)
    if (!t.joinHintAt && HasAny(low, { "launchgame", "ugcexperiencecontroller: join", "join snapshot", "game_join_loadtime", "gamejoinloadtime" })) t.joinHintAt = LineTime(line);
    // [FLog::Output] ! Joining game '<job>' place 2413927524 at 10.33.9.211
    if (HasAny(low, { "joining game", "joining server", "joining place", "join game '" })) {
        uint64_t place = NumberAfter(low, { "' place", " place ", "placeid", "place id" });
        if (place) { MarkJoined(t, line, FindGuid(line), place); return Ev::Join; }
        return Ev::None;
    }
    // [FLog::GameJoinLoadTime] Report game_join_loadtime: placeid:..., ..., universeid:847722000, ...
    // Also the backup for the join itself: if the line above ever changes, this one still says
    // you got into a game (and which one).
    if (HasAny(low, { "universeid", "universe id", "gameid:" }) && HasAny(low, { "game_join", "gamejoin", "join_time", "jointime", "loadtime" })) {
        uint64_t u = NumberAfter(low, { "universeid", "universe id" });
        if (!g.inGame) {
            uint64_t place = NumberAfter(low, { "placeid", "place id" });
            if (place) { MarkJoined(t, line, "", place); g.universeId = u;   /* no server id here (its GUID is a session id) */ util::Log("game: join seen through the load-time line (the usual join line wasn't there)"); return Ev::Join; }
        }
        if (u) g.universeId = u;
        return Ev::None;
    }
    // [FLog::Network] UDMUX Address = 128.116.86.33, Port = 54948 | RCC Server Address = ...
    // (the UDMUX one is the public address; the RCC one is internal, 10.x)
    if (HasAny(low, { "udmux", "server address", "connecting to server", "connected to server" })) {
        size_t at = low.find("udmux");
        std::string ip = FindIp(line, at == std::string::npos ? 0 : at);
        if (!ip.empty() && ip.rfind("10.", 0) != 0 && ip.rfind("192.168.", 0) != 0 && ip.rfind("127.", 0) != 0) {
            g.serverIp = ip;
            return Ev::Server;
        }
        return Ev::None;
    }
    // [FLog::Network] Lost connection with reason : <message>
    if (HasAny(low, { "lost connection with reason", "disconnected with reason", "lost connection to server" })) {   // never a bare "connection lost": web requests say that too
        auto c = line.find(':', low.find("reason") == std::string::npos ? 0 : low.find("reason"));
        t.lostReason = c != std::string::npos ? line.substr(c + 1) : "";
        while (!t.lostReason.empty() && (t.lostReason.front() == ' ')) t.lostReason.erase(0, 1);
        while (!t.lostReason.empty() && (t.lostReason.back() == '\r' || t.lostReason.back() == ' ')) t.lostReason.pop_back();
        t.lostAt = LineTime(line);
        g.inGame = false;
        return Ev::Lost;
    }
    if (HasAny(low, { "time to disconnect replication data", "leaveugcgame", "leaving game" })) {
        bool was = g.inGame;
        g.inGame = false;
        return was ? Ev::Leave : Ev::None;
    }
    return Ev::None;
}

// ---------------------------------------------------------------- lookups (games thread)
static uint64_t LookupUniverse(uint64_t place) {
    {
        std::lock_guard lk(g_mx);
        auto it = g_placeToUniverse.find(place);
        if (it != g_placeToUniverse.end()) return it->second;
    }
    std::string body; uint64_t u = 0;
    if (http::Get("https://apis.roblox.com/universes/v1/places/" + std::to_string(place) + "/universe", body) == 200) {
        try { u = json::parse(body).value("universeId", 0ULL); } catch (...) {}
    }
    std::lock_guard lk(g_mx);
    g_placeToUniverse[place] = u;
    return u;
}

static void FetchInfo(uint64_t universe) {
    Info gi;
    std::string body;
    if (http::Get("https://games.roblox.com/v1/games?universeIds=" + std::to_string(universe), body) == 200) {
        try {
            auto d = json::parse(body)["data"];
            if (!d.empty()) { gi.name = d[0].value("name", ""); gi.creator = d[0]["creator"].value("name", ""); }
        } catch (...) {}
    }
    if (http::Get("https://thumbnails.roblox.com/v1/games/icons?universeIds=" + std::to_string(universe) +
                  "&returnPolicy=PlaceHolder&size=256x256&format=Png&isCircular=false", body) == 200) {
        try {
            auto d = json::parse(body)["data"];
            if (!d.empty()) gi.icon = d[0].value("imageUrl", "");
        } catch (...) {}
    }
    gi.done = true;
    std::lock_guard lk(g_mx);
    g_info[universe] = gi;
    auto h = g_hist.find(universe);
    if (h != g_hist.end()) {
        if (!gi.name.empty()) h->second.name = gi.name;
        if (!gi.creator.empty()) h->second.creator = gi.creator;
        if (!gi.icon.empty()) h->second.icon = gi.icon;
        g_histDirty = true;
    }
}

// Roblox's public game servers sit behind 128.116.x.x; only that address (never yours) is looked up.
static void FetchServer(const std::string& ip) {
    Server s;
    std::string body;
    if (http::Get("https://ipinfo.io/" + ip + "/json", body) == 200) {
        try {
            auto j = json::parse(body);
            s.city = j.value("city", ""); s.region = j.value("region", ""); s.country = j.value("country", "");
        } catch (...) {}
    }
    s.done = true;
    std::lock_guard lk(g_mx);
    g_server[ip] = s;
}

static Info InfoBlocking(uint64_t u) {
    { std::lock_guard lk(g_mx); auto it = g_info.find(u); if (it != g_info.end() && it->second.done) return it->second; }
    FetchInfo(u);
    std::lock_guard lk(g_mx); return g_info[u];
}

static Server ServerBlocking(const std::string& ip) {
    { std::lock_guard lk(g_mx); auto it = g_server.find(ip); if (it != g_server.end() && it->second.done) return it->second; }
    FetchServer(ip);
    std::lock_guard lk(g_mx); return g_server[ip];
}

static std::string CountryName(const std::string& code) {
    static const std::map<std::string, std::string> k = {
        { "US", "United States" }, { "GB", "United Kingdom" }, { "DE", "Germany" }, { "FR", "France" }, { "NL", "Netherlands" },
        { "SG", "Singapore" }, { "JP", "Japan" }, { "AU", "Australia" }, { "IN", "India" }, { "BR", "Brazil" }, { "PL", "Poland" },
        { "HK", "Hong Kong" }, { "CA", "Canada" }, { "MX", "Mexico" }, { "ES", "Spain" }, { "IT", "Italy" }, { "KR", "South Korea" },
    };
    auto it = k.find(code);
    return it != k.end() ? it->second : code;
}

static std::string Where(const Server& s) {
    if (s.city.empty() && s.country.empty()) return lang::T("Unknown region");
    std::string r = s.city;
    if (!s.region.empty() && s.region != s.city) r += (r.empty() ? "" : ", ") + s.region;
    if (!s.country.empty()) r += (r.empty() ? "" : ", ") + CountryName(s.country);
    return r;
}

// ---------------------------------------------------------------- links
std::string PlayUri(uint64_t placeId, const std::string& jobId) {
    std::string u = "roblox://experiences/start?placeId=" + std::to_string(placeId);
    if (!jobId.empty()) u += "&gameInstanceId=" + jobId;
    return u;
}

std::string InviteLink(uint64_t placeId, const std::string& jobId) {
    std::string u = "https://www.roblox.com/games/start?placeId=" + std::to_string(placeId);
    if (!jobId.empty()) u += "&gameInstanceId=" + jobId;
    return u;
}

static void CopyText(const std::string& s) {
    std::wstring w = util::Widen(s);
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (g) {
        memcpy(GlobalLock(g), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
    }
    CloseClipboard();
}

// ---------------------------------------------------------------- events
static HWND WindowOf(DWORD pid) {
    for (auto& r : sysmon::Get().roblox) if (r.pid == pid) return r.hwnd;
    return nullptr;
}

static void ShowServerCard(const Client& c) {
    uint64_t u = c.universeId ? c.universeId : LookupUniverse(c.placeId);
    Info gi = u ? InfoBlocking(u) : Info{};
    Server sv = c.serverIp.empty() ? Server{} : ServerBlocking(c.serverIp);
    card::Spec s;
    s.kind = card::kServer;
    s.title = gi.name.empty() ? lang::T("Joined a game") : gi.name;
    s.body = Where(sv);
    s.sub = gi.creator.empty() ? lang::T("Server") : lang::T("by") + std::string(" ") + gi.creator;
    s.iconUrl = gi.icon;
    s.buttons = { lang::T("Copy invite link") };
    uint64_t place = c.placeId; std::string job = c.jobId;
    s.onButton = [place, job](int b) {
        if (b == 0) { CopyText(InviteLink(place, job)); }
    };
    s.seconds = 8;
    s.anchor = WindowOf(c.pid);
    card::Show(s);
}

// Disconnects worth rejoining: the network dropped or the server went away. Not kicks, bans,
// "joined from another device", or anything the player chose.
static bool Reconnectable(const std::string& reason) {
    std::string r = util::ToLower(reason);
    const char* never[] = { "kick", "ban", "another device", "same account", "removed", "teleport", "shut down by", "unauthorized" };
    for (auto n : never) if (r.find(n) != std::string::npos) return false;
    return true;
}

static void Reconnect(DWORD pid, uint64_t place, std::string job, bool sameServer) {
    g_reconnects.push_back(Now());
    util::Log("reconnect: client %lu place %llu %s", pid, place, sameServer && !job.empty() ? "same server" : "any server");
    sysmon::Kill(pid);
    for (int i = 0; i < 30 && sysmon::RobloxCount() > 0; ++i) {   // let the old one let go of its files
        bool gone = true;
        for (auto& r : sysmon::Get().roblox) if (r.pid == pid) gone = false;
        if (gone) break;
        Sleep(100);
    }
    launcher::Queue(PlayUri(place, sameServer ? job : std::string()));
}

struct PendingReconnect { DWORD pid = 0; uint64_t place = 0; std::string job; int64_t fireAt = 0; bool sameServer = true; };
static std::mutex g_pendMx;
static PendingReconnect g_pend;
static std::atomic<bool> g_fireNow{false};

void CancelReconnect() { g_reconnectCancel = true; }

static void OnLost(Track& t, const Config& cfg) {
    if (!cfg.games.autoReconnect || !t.c.placeId) return;
    if (!Reconnectable(t.lostReason)) { util::Log("lost connection (%s): not reconnecting", t.lostReason.c_str()); return; }
    while (!g_reconnects.empty() && Now() - g_reconnects.front() > 600) g_reconnects.pop_front();
    if (g_reconnects.size() >= 3) { util::Log("lost connection: 3 rejoins in 10 min, giving up"); return; }
    {
        std::lock_guard lk(g_pendMx);
        g_pend = { t.c.pid, t.c.placeId, t.c.jobId, Now() + 30, cfg.games.sameServer };
    }
    g_reconnectCancel = false;
    g_fireNow = false;
    Info gi;
    { std::lock_guard lk(g_mx); gi = g_info[t.c.universeId]; }
    card::Spec s;
    s.kind = card::kReconnect;
    s.title = lang::T("Connection lost");
    s.body = lang::T("Rejoining in %d s");
    s.sub = gi.name.empty() ? t.lostReason : gi.name;
    s.iconUrl = gi.icon;
    s.buttons = { lang::T("Rejoin now"), lang::T("Cancel") };
    s.onButton = [](int b) {
        if (b == 0) g_fireNow = true;
        else g_reconnectCancel = true;
    };
    s.countdown = 5;
    s.seconds = 30;
    s.anchor = WindowOf(t.c.pid);
    card::Show(s);
}

static void TickReconnect() {
    PendingReconnect p;
    { std::lock_guard lk(g_pendMx); p = g_pend; }
    if (!p.pid) return;
    auto clear = [] { std::lock_guard lk(g_pendMx); g_pend = {}; };
    if (g_reconnectCancel) { clear(); card::Dismiss(card::kReconnect); util::Log("reconnect cancelled"); return; }
    // The client closed (the player gave up) or got back in by itself: nothing to do.
    auto it = g_tracks.find(p.pid);
    if (it == g_tracks.end() || (it->second.c.inGame && it->second.lostAt == 0)) { clear(); card::Dismiss(card::kReconnect); return; }
    if (g_fireNow || Now() >= p.fireAt) {
        clear();
        card::Dismiss(card::kReconnect);
        Reconnect(p.pid, p.place, p.job, p.sameServer);
    }
}

// A client that dies of an exception (exit code 0xC0000005 and friends) while in a game: offer to
// rejoin. Closing Roblox normally, Leave, Alt+F4, and Noirstrap's own Close all exit with 0.
static void OnCrash(const Client& c, const Config& cfg) {
    Info gi;
    { std::lock_guard lk(g_mx); gi = g_info[c.universeId]; }
    card::Spec s;
    s.kind = card::kCrash;
    s.title = lang::T("Roblox crashed");
    s.body = gi.name.empty() ? lang::T("Your game closed unexpectedly.") : gi.name;
    s.sub = lang::T("Rejoin to jump back in.");
    s.iconUrl = gi.icon;
    s.buttons = { lang::T("Rejoin"), lang::T("Dismiss") };
    uint64_t place = c.placeId; std::string job = c.jobId; bool same = cfg.games.sameServer;
    s.onButton = [place, job, same](int b) { if (b == 0) launcher::Queue(PlayUri(place, same ? job : std::string())); };
    s.seconds = 20;
    card::Show(s);
}

// Alt+R: rejoin the server you were on. With a client in front, that client is closed and
// sent back to its own server; otherwise the last server in your history opens.
void RejoinNow() {
    static std::atomic<int64_t> last{0};
    int64_t now = Now();
    if (now - last < 4) return;   // one at a time: a held / double press doesn't launch twice
    last = now;

    HWND fg = GetForegroundWindow();
    DWORD fgPid = 0; GetWindowThreadProcessId(fg, &fgPid);
    Client c;
    bool focused = false;
    for (auto& r : sysmon::Get().roblox) if (r.pid == fgPid) focused = true;
    if (focused && (!ClientFor(fgPid, c) || !c.placeId)) {
        card::Spec s; s.kind = card::kInfo; s.title = lang::T("Not in a game yet"); s.seconds = 2; s.anchor = fg;
        card::Show(s);
        return;
    }
    uint64_t place = 0, universe = 0; std::string job;
    if (focused) { place = c.placeId; universe = c.universeId; job = c.jobId; }
    else {
        auto h = History();
        if (h.empty() || !h[0].placeId) {
            card::Spec s; s.kind = card::kInfo; s.title = lang::T("No server to rejoin yet"); s.seconds = 3;
            card::Show(s);
            return;
        }
        place = h[0].placeId; universe = h[0].universeId; job = h[0].lastJob;
    }
    Info gi;
    { std::lock_guard lk(g_mx); gi = g_info[universe]; }
    card::Spec s;
    s.kind = card::kInfo;
    s.title = lang::T("Rejoining");
    s.body = gi.name;
    s.iconUrl = gi.icon;
    s.seconds = 3;
    if (focused) s.anchor = fg;
    card::Show(s);
    util::Log("rejoin key: %s place %llu", focused ? "focused client" : "last server", place);
    DWORD pid = focused ? fgPid : 0;
    bool multiOn;
    { std::lock_guard lk(config::Mutex()); multiOn = config::Get().multiInstance; }
    std::thread([pid, place, job, multiOn] {
        if (pid && multiOn) {
            // Hand-off: the new client starts while you keep playing in the old one. The old one only
            // closes once the new one has actually got into the server ("! Joining game" in its log),
            // so a full server or a failed join never costs you the spot you're in. (Roblox kicks the
            // old one for "same account" at that moment anyway; it's closed right after.)
            std::set<DWORD> before;
            for (auto& r : sysmon::Get().roblox) before.insert(r.pid);
            uint64_t t0 = GetTickCount64();
            launcher::ClearError();
            launcher::Queue(PlayUri(place, job));
            DWORD fresh = 0;
            bool joined = false;
            while (GetTickCount64() - t0 < 90000) {
                Sleep(200);
                if (GetTickCount64() - t0 > 1500 && !launcher::Busy() && !launcher::LastError().empty()) break;   // launch failed
                bool freshAlive = false;
                for (auto& r : sysmon::Get().roblox) {
                    if (!fresh && !before.count(r.pid)) fresh = r.pid;
                    if (r.pid == fresh) freshAlive = true;
                }
                if (fresh && !freshAlive) break;   // the new client closed (join error, crash)
                Client gc;
                if (fresh && ClientFor(fresh, gc) && gc.inGame) { joined = true; break; }
            }
            if (joined) { util::Log("rejoin key: the new client is in the server, closing the old one"); sysmon::Kill(pid); }
            else util::Log("rejoin key: the new client didn't get in, keeping the old one");
            return;
        }
        if (pid) {
            sysmon::Kill(pid);
            for (int i = 0; i < 30; ++i) {   // let the old one let go of its files
                bool gone = true;
                for (auto& r : sysmon::Get().roblox) if (r.pid == pid) gone = false;
                if (gone) break;
                Sleep(100);
            }
        }
        launcher::Queue(PlayUri(place, job));
    }).detach();
}

// ---------------------------------------------------------------- history bookkeeping
static void Account(Track& t, const Config& cfg) {
    Client& c = t.c;
    if (!cfg.games.history || !c.inGame || !c.universeId) return;
    int64_t now = Now();
    std::lock_guard lk(g_mx);
    Played& p = g_hist[c.universeId];
    if (p.lastJob != c.jobId) {   // a new server = a new session
        p.sessions++;
        p.lastJob = c.jobId;
        g_accounted[c.universeId] = c.joinedAt;
    }
    p.universeId = c.universeId;
    p.placeId = c.placeId;
    p.lastPlayed = now;
    int64_t from = std::max(g_accounted[c.universeId], c.joinedAt);
    if (now > from) {
        int64_t d = std::min<int64_t>(now - from, 120);   // ignore gaps (sleep, clock jumps)
        p.seconds += d;
        g_days[DayIndex(now)][c.universeId] += d;
        g_accounted[c.universeId] = now;
    }
    auto gi = g_info.find(c.universeId);
    if (gi != g_info.end() && gi->second.done) {
        if (!gi->second.name.empty()) p.name = gi->second.name;
        if (!gi->second.creator.empty()) p.creator = gi->second.creator;
        if (!gi->second.icon.empty()) p.icon = gi->second.icon;
    } else if (std::find(g_wantInfo.begin(), g_wantInfo.end(), c.universeId) == g_wantInfo.end() && !g_info.count(c.universeId)) {
        g_wantInfo.push_back(c.universeId);
    }
    g_histDirty = true;
}

// ---------------------------------------------------------------- loop
static void TailLog(Track& t, const Config& cfg) {
    HANDLE h = CreateFileW(t.log.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{}; GetFileSizeEx(h, &size);
    if ((uint64_t)size.QuadPart < t.offset) t.offset = 0;
    LARGE_INTEGER pos{}; pos.QuadPart = (LONGLONG)t.offset;
    SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
    std::string buf(256 * 1024, '\0');
    DWORD got = 0;
    std::vector<Ev> evs;
    while (ReadFile(h, buf.data(), (DWORD)buf.size(), &got, nullptr) && got) {
        t.offset += got;
        t.partial.append(buf.data(), got);
        size_t start = 0, nl;
        while ((nl = t.partial.find('\n', start)) != std::string::npos) {
            Ev e;
            {
                std::lock_guard lk(g_mx);
                e = ParseLine(t, t.partial.substr(start, nl - start));
            }
            if (e != Ev::None && t.live) evs.push_back(e);
            if (e == Ev::Join && t.live) t.pendingJoin = t.c.jobId;
            start = nl + 1;
        }
        t.partial.erase(0, start);
    }
    CloseHandle(h);
    bool wasLive = t.live;
    t.live = true;
    if (!wasLive) return;   // first read = catching up on what happened before Noirstrap was watching

    for (Ev e : evs) {
        if (e == Ev::Lost) OnLost(t, cfg);
        if (e == Ev::Join) util::Log("game: client %lu joined place %llu", t.c.pid, t.c.placeId);
    }
}

static void Loop() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    { std::lock_guard lk(g_mx); LoadHistory(); }
    while (g_run) {
        Config cfg;
        { std::lock_guard lk(config::Mutex()); cfg = config::Get(); }
        sysmon::Snapshot s = sysmon::Get();

        std::set<DWORD> alive;
        for (auto& r : s.roblox) {
            alive.insert(r.pid);
            if (r.focused) g_lastFocus = r.pid;
            Track* tp;
            {
                std::lock_guard lk(g_mx);
                tp = &g_tracks[r.pid];
                tp->c.pid = r.pid;
            }
            Track& t = *tp;
            if (!t.c.startedAt) t.c.startedAt = ProcessStart(r.pid);
            if (!t.proc)
                if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, r.pid))
                    t.proc = std::shared_ptr<void>(h, CloseHandle);
            if (t.log.empty() && t.c.startedAt) {
                t.log = FindLogFor(t.c.startedAt);
                if (!t.log.empty()) g_claimed.insert(t.log);
                // a client that started after Noirstrap: everything in its log is live
                if (!t.log.empty() && t.c.startedAt > Now() - 20) t.live = true;
            }
            if (!t.log.empty()) TailLog(t, cfg);
            // Roblox said it was joining a game but none of the join wordings matched: it has most
            // likely changed its logs. Say so once, instead of the games features quietly doing nothing.
            if (t.live && t.joinHintAt && !t.joinSeen && !t.warned && Now() - t.joinHintAt > 90) {
                t.warned = true;
                static bool once = false;
                util::Log("game: client %lu joined something but no join line matched, Roblox may have changed its logs", r.pid);
                if (!once) {
                    once = true;
                    card::Spec s; s.kind = card::kInfo;
                    s.title = lang::T("Noirstrap couldn't tell which game you're in");
                    s.body = lang::T("Roblox may have changed its logs. Games, rejoin and server info may not work until Noirstrap updates.");
                    s.seconds = 8;
                    card::Show(s);
                }
            }
        }
        std::vector<Client> crashed;
        for (auto it = g_tracks.begin(); it != g_tracks.end();) {
            if (!alive.count(it->first)) {
                Track& t = it->second;
                DWORD code = STILL_ACTIVE;
                if (t.proc && WaitForSingleObject(t.proc.get(), 0) == WAIT_OBJECT_0) GetExitCodeProcess(t.proc.get(), &code);
                if (code != STILL_ACTIVE) util::Log("game: client %lu exited (0x%08lX)", it->first, code);
                if (code != STILL_ACTIVE && code >= 0xC0000000 && t.live && t.c.inGame && t.c.placeId && !t.lostAt) crashed.push_back(t.c);
                std::lock_guard lk(g_mx);
                g_claimed.erase(t.log);
                it = g_tracks.erase(it);
            } else ++it;
        }
        for (auto& c : crashed) {
            util::Log("game: client %lu crashed in place %llu", c.pid, c.placeId);
            if (cfg.games.crashCard) OnCrash(c, cfg);
        }
        if (!alive.count(g_lastFocus)) g_lastFocus = alive.empty() ? 0 : *alive.begin();

        // universe ids the log didn't give us yet, then the server card for fresh joins
        for (auto& [pid, t] : g_tracks) {
            if (t.c.inGame && !t.c.universeId && t.c.placeId) {
                uint64_t u = LookupUniverse(t.c.placeId);
                std::lock_guard lk(g_mx); t.c.universeId = u;
            }
            if (!t.pendingJoin.empty() && t.c.inGame && t.c.jobId == t.pendingJoin) {
                // wait a moment for the server address line
                if (!t.c.serverIp.empty() || Now() - t.c.joinedAt > 4) {
                    t.pendingJoin.clear();
                    if (cfg.games.serverCard) ShowServerCard(t.c);
                    card::Dismiss(card::kReconnect);
                }
            } else if (!t.c.inGame) t.pendingJoin.clear();
            Account(t, cfg);
        }
        TickReconnect();

        // background lookups the UI asked for
        for (int i = 0; i < 4; ++i) {
            uint64_t u = 0; std::string ip;
            {
                std::lock_guard lk(g_mx);
                if (!g_wantInfo.empty()) { u = g_wantInfo.front(); g_wantInfo.pop_front(); }
                else if (!g_wantServer.empty()) { ip = g_wantServer.front(); g_wantServer.pop_front(); }
            }
            if (u) FetchInfo(u);
            else if (!ip.empty()) FetchServer(ip);
            else break;
        }

        {
            std::lock_guard lk(g_mx);
            if (g_histDirty && GetTickCount64() - g_histSavedAt > 30000) SaveHistory();
        }
        for (int i = 0; i < 10 && g_run; ++i) { Sleep(100); if (g_fireNow) break; }
    }
    { std::lock_guard lk(g_mx); if (g_histDirty) SaveHistory(); }
    CoUninitialize();
}

// ---------------------------------------------------------------- API
void Start() { if (g_run) return; g_run = true; g_thread = std::thread(Loop); }
void Stop() { g_run = false; if (g_thread.joinable()) g_thread.join(); }

std::vector<Client> Clients() {
    std::lock_guard lk(g_mx);
    std::vector<Client> r;
    for (auto& [p, t] : g_tracks) r.push_back(t.c);
    return r;
}

bool ClientFor(DWORD pid, Client& out) {
    std::lock_guard lk(g_mx);
    auto it = g_tracks.find(pid);
    if (it == g_tracks.end()) return false;
    out = it->second.c;
    return true;
}

DWORD LastFocused() { return g_lastFocus; }

Info GameInfo(uint64_t u) {
    if (!u) return {};
    std::lock_guard lk(g_mx);
    auto it = g_info.find(u);
    if (it != g_info.end()) return it->second;
    g_info[u] = {};   // marks it requested
    g_wantInfo.push_back(u);
    return {};
}

Server ServerInfo(const std::string& ip) {
    if (ip.empty()) return {};
    std::lock_guard lk(g_mx);
    auto it = g_server.find(ip);
    if (it != g_server.end()) return it->second;
    g_server[ip] = {};
    g_wantServer.push_back(ip);
    return {};
}

std::vector<Played> History() {
    std::lock_guard lk(g_mx);
    std::vector<Played> r;
    for (auto& [u, p] : g_hist) r.push_back(p);
    std::sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.lastPlayed > b.lastPlayed; });
    return r;
}

Week ThisWeek() {
    std::lock_guard lk(g_mx);
    Week w; w.perDay.assign(7, 0);
    int64_t today = DayIndex(Now());
    std::map<uint64_t, int64_t> per;
    for (auto& [d, m] : g_days) {
        int64_t ago = today - d;
        if (ago < 0 || ago > 6) continue;
        for (auto& [u, s] : m) { w.perDay[6 - ago] += s; w.seconds += s; per[u] += s; }
    }
    for (auto& [u, s] : per) if (s > w.topSeconds) { w.topSeconds = s; w.topUniverse = u; }
    return w;
}

void SetFavorite(uint64_t u, bool on) {
    std::lock_guard lk(g_mx);
    auto it = g_hist.find(u);
    if (it != g_hist.end()) { it->second.favorite = on; SaveHistory(); }
}

void Forget(uint64_t u) {
    std::lock_guard lk(g_mx);
    g_hist.erase(u); g_accounted.erase(u);
    for (auto& [d, m] : g_days) m.erase(u);
    SaveHistory();
}

void ClearHistory() {
    std::lock_guard lk(g_mx);
    std::map<uint64_t, Played> favs;
    for (auto& [u, p] : g_hist) if (p.favorite) { Played f = p; f.seconds = 0; f.sessions = 0; favs[u] = f; }
    g_hist = favs; g_days.clear(); g_accounted.clear();
    SaveHistory();
}

bool ActiveProfile(GameProfile& out, uint64_t* universe) {
    DWORD fgPid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &fgPid);
    uint64_t u = 0;
    {
        std::lock_guard lk(g_mx);
        auto it = g_tracks.find(fgPid);
        if (it == g_tracks.end()) it = g_tracks.find(g_lastFocus);
        if (it == g_tracks.end() || !it->second.c.inGame || !it->second.c.universeId) return false;
        u = it->second.c.universeId;
    }
    if (universe) *universe = u;
    std::lock_guard lk2(config::Mutex());   // never while holding g_mx: the UI takes config first, then us
    auto& prof = config::Get().games.profiles;
    auto p = prof.find(std::to_string(u));
    if (p == prof.end() || !p->second.enabled) return false;
    out = p->second;
    return true;
}

uint64_t UniverseOfPlace(uint64_t place) { return place ? LookupUniverse(place) : 0; }

void SelfTest(const std::wstring& log) {
    Track t; t.log = log;
    std::string all; util::ReadFileBytes(log, all);
    size_t start = 0, nl;
    while ((nl = all.find('\n', start)) != std::string::npos) {
        Ev e = ParseLine(t, all.substr(start, nl - start));
        if (e == Ev::Join) util::Log("games-selftest: JOIN place=%llu job=%s", t.c.placeId, t.c.jobId.c_str());
        if (e == Ev::Server) util::Log("games-selftest: SERVER %s universe=%llu", t.c.serverIp.c_str(), t.c.universeId);
        if (e == Ev::Leave) util::Log("games-selftest: LEAVE");
        if (e == Ev::Lost) util::Log("games-selftest: LOST \"%s\" reconnect=%d", t.lostReason.c_str(), Reconnectable(t.lostReason));
        start = nl + 1;
    }
    if (!t.c.serverIp.empty()) {
        Server s = ServerBlocking(t.c.serverIp);
        util::Log("games-selftest: server region \"%s\"", Where(s).c_str());
    }
    if (t.c.universeId) {
        Info i = InfoBlocking(t.c.universeId);
        util::Log("games-selftest: game \"%s\" by \"%s\" icon=%s", i.name.c_str(), i.creator.c_str(), i.icon.empty() ? "no" : "yes");
    }
}

}
