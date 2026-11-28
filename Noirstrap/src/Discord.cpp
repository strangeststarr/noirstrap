#include "Discord.h"
#include "Config.h"
#include "SysMonitor.h"
#include "Games.h"
#include "Http.h"
#include "Util.h"
#include <nlohmann/json.hpp>
#include <shlobj.h>
#include <thread>
#include <atomic>
#include <mutex>
#include <map>
#include <set>
#include <ctime>

using nlohmann::json;

namespace discord {

static std::thread g_thread;
static std::atomic<bool> g_run{false};
static std::atomic<int> g_state{(int)State::Off};
static std::mutex g_mx;
static std::string g_detail;

// ---------------------------------------------------------------- IPC
struct Pipe {
    HANDLE h = INVALID_HANDLE_VALUE;
    bool Open() {
        for (int i = 0; i < 10; ++i) {
            std::wstring name = L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(i);
            h = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) return true;
        }
        return false;
    }
    void Close() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    bool Send(uint32_t op, const std::string& payload) {
        std::string frame(8, '\0');
        uint32_t len = (uint32_t)payload.size();
        memcpy(frame.data(), &op, 4); memcpy(frame.data() + 4, &len, 4);
        frame += payload;
        DWORD w = 0;
        return WriteFile(h, frame.data(), (DWORD)frame.size(), &w, nullptr) && w == frame.size();
    }
    // Reads one frame (blocking). Returns false on a broken pipe.
    bool Read(uint32_t& op, std::string& payload) {
        uint32_t hdr[2]; DWORD r = 0;
        if (!ReadFile(h, hdr, 8, &r, nullptr) || r != 8) return false;
        op = hdr[0]; payload.assign(hdr[1], '\0');
        DWORD total = 0;
        while (total < hdr[1]) {
            if (!ReadFile(h, payload.data() + total, hdr[1] - total, &r, nullptr) || !r) return false;
            total += r;
        }
        return true;
    }
    // Drops replies we don't care about without blocking.
    bool Drain() {
        for (;;) {
            DWORD avail = 0;
            if (!PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr)) return false;
            if (avail < 8) return true;
            uint32_t op; std::string p;
            if (!Read(op, p)) return false;
            if (op == 2) return false;  // CLOSE
        }
    }
};

static void SetState(State s, const std::string& detail = {}) {
    g_state = (int)s;
    std::lock_guard lk(g_mx);
    g_detail = detail;
}

static json BuildActivity(const Config& c, const sysmon::Snapshot& s, DWORD focusPid) {
    games::Client gc;
    bool have = games::ClientFor(focusPid, gc);
    const games::Client* g = have ? &gc : nullptr;
    int count = (int)s.roblox.size();
    std::string tail = count > 1 ? "  ·  " + std::to_string(count) + " clients" : "  ·  via Noirstrap";

    json a = json::object();
    a["instance"] = false;
    json assets = json::object();
    assets["small_text"] = "Noirstrap";

    if (g && g->inGame && c.discordShowGame) {
        games::Info gi = games::GameInfo(g->universeId);
        a["details"] = gi.name.empty() ? "In a game" : gi.name;
        a["state"] = (gi.creator.empty() ? std::string("Roblox") : "by " + gi.creator) + tail;
        if (!gi.icon.empty()) { assets["large_image"] = gi.icon; assets["large_text"] = gi.name; }
        a["timestamps"] = { { "start", g->joinedAt } };
        if (g->placeId) {
            a["buttons"] = json::array({ { { "label", "View game" }, { "url", "https://www.roblox.com/games/" + std::to_string(g->placeId) } } });
            // opt-in: a second button that drops friends into this exact server
            if (c.games.discordJoin && !g->jobId.empty())
                a["buttons"].push_back({ { "label", "Join server" }, { "url", games::InviteLink(g->placeId, g->jobId) } });
        }
    } else {
        a["details"] = "Playing Roblox";
        a["state"] = std::string(g && g->inGame ? "In a game" : "In the menus") + tail;
        int64_t start = g ? (g->inGame && g->joinedAt ? g->joinedAt : g->startedAt) : 0;
        if (start) a["timestamps"] = { { "start", start } };
    }
    if (assets.size() > 1) a["assets"] = assets;
    return a;
}

static void Loop() {
    Pipe pipe;
    std::string connectedId, lastSent;
    uint64_t nextConnect = 0;
    int nonce = 0;

    while (g_run) {
        Config c;
        { std::lock_guard lk(config::Mutex()); c = config::Get(); }
        const std::string appId = kAppId;
        sysmon::Snapshot s = sysmon::Get();

        DWORD lastFocus = games::LastFocused();

        // ---- connection
        bool want = c.discordPresence;
        if (!want) { if (pipe.h != INVALID_HANDLE_VALUE) { pipe.Close(); lastSent.clear(); } SetState(State::Off); Sleep(1000); continue; }
        if (pipe.h != INVALID_HANDLE_VALUE && connectedId != appId) { pipe.Close(); lastSent.clear(); }
        if (pipe.h == INVALID_HANDLE_VALUE) {
            if (GetTickCount64() < nextConnect) { Sleep(500); continue; }
            nextConnect = GetTickCount64() + 10000;
            if (!pipe.Open()) { SetState(State::DiscordClosed); continue; }
            uint32_t op; std::string reply;
            if (!pipe.Send(0, json({ { "v", 1 }, { "client_id", appId } }).dump()) || !pipe.Read(op, reply) || op != 1) {
                std::string msg;
                try { msg = json::parse(reply).value("message", ""); } catch (...) {}
                util::Log("discord: handshake refused (%s)", msg.c_str());
                pipe.Close();
                SetState(State::Rejected, msg.empty() ? "Discord refused the Application ID" : msg);
                nextConnect = GetTickCount64() + 30000;
                continue;
            }
            connectedId = appId; lastSent.clear();
            std::string user;
            try { user = json::parse(reply)["data"]["user"].value("username", ""); } catch (...) {}
            util::Log("discord: connected%s%s", user.empty() ? "" : " as ", user.c_str());
            SetState(State::Connected, user);
        }

        // ---- activity
        json args = { { "pid", (int)GetCurrentProcessId() } };
        if (!s.roblox.empty()) args["activity"] = BuildActivity(c, s, lastFocus);   // no activity = clear
        std::string key = args.dump();
        if (key != lastSent) {
            json msg = { { "cmd", "SET_ACTIVITY" }, { "args", args }, { "nonce", std::to_string(++nonce) } };
            if (!pipe.Send(1, msg.dump())) { pipe.Close(); SetState(State::DiscordClosed); continue; }
            uint32_t op; std::string reply;
            if (pipe.Read(op, reply)) {
                try {
                    auto r = json::parse(reply);
                    if (r.value("evt", "") == "ERROR") util::Log("discord: SET_ACTIVITY error: %s", r["data"].value("message", "").c_str());
                } catch (...) {}
            }
            lastSent = key;
        } else if (!pipe.Drain()) { pipe.Close(); SetState(State::DiscordClosed); continue; }

        for (int i = 0; i < 20 && g_run; ++i) Sleep(100);
    }
    if (pipe.h != INVALID_HANDLE_VALUE) {
        pipe.Send(1, json({ { "cmd", "SET_ACTIVITY" }, { "args", { { "pid", (int)GetCurrentProcessId() } } }, { "nonce", "bye" } }).dump());
        pipe.Close();
    }
}

// --discord-selftest <log>: the log parser now lives in games::SelfTest.
void SelfTest(const std::wstring& logPath) { games::SelfTest(logPath); }

// --discord-handshake <appId>: open the IPC pipe and report what Discord answers.
void HandshakeTest(const std::string& appId) {
    Pipe p;
    if (!p.Open()) { util::Log("handshake test: Discord pipe not found"); return; }
    uint32_t op = 0; std::string reply;
    bool sent = p.Send(0, json({ { "v", 1 }, { "client_id", appId } }).dump());
    bool got = sent && p.Read(op, reply);
    util::Log("handshake test: sent=%d got=%d op=%u reply=%s", sent, got, op, reply.c_str());
    p.Close();
}

void Start() { g_run = true; g_thread = std::thread(Loop); }
void Stop() { g_run = false; if (g_thread.joinable()) g_thread.join(); }
State GetState() { return (State)g_state.load(); }

std::string Describe() {
    std::string d; { std::lock_guard lk(g_mx); d = g_detail; }
    switch (GetState()) {
        case State::Off: return "Off";
        case State::DiscordClosed: return "Waiting for the Discord app to be open";
        case State::Connected: return d.empty() ? "Connected to Discord" : "Connected to Discord as " + d;
        case State::Rejected: return "Discord said: " + d;
    }
    return {};
}

}
