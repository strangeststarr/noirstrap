#include "BrowserLink.h"
#include "Media.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <nlohmann/json.hpp>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <algorithm>

#pragma comment(lib, "ws2_32")

using nlohmann::json;

namespace browserlink {

static const int kPorts[] = { 47821, 47822, 47823 };

struct Conn {
    SOCKET s = INVALID_SOCKET;
    int id = 0;
    std::string browser;
    std::mutex sendMx;
    std::atomic<bool> alive{true};
};

static std::atomic<bool> g_run{false};
static std::thread g_listener;
static SOCKET g_listen = INVALID_SOCKET;
static std::mutex g_mx;
static State g_state;
static std::map<int, std::shared_ptr<Conn>> g_conns;
static std::vector<std::thread> g_workers;
static int g_nextConn = 1;

State Get() { std::lock_guard lk(g_mx); return g_state; }

// ------------------------------------------------------------------ helpers
static std::string Base64(const unsigned char* d, size_t n) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        o += t[v >> 18 & 63]; o += t[v >> 12 & 63];
        o += i + 1 < n ? t[v >> 6 & 63] : '=';
        o += i + 2 < n ? t[v & 63] : '=';
    }
    return o;
}

static bool Sha1(const std::string& in, unsigned char out[20]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, nullptr, 0) != 0) return false;
    NTSTATUS st = BCryptHash(alg, nullptr, 0, (PUCHAR)in.data(), (ULONG)in.size(), out, 20);
    BCryptCloseAlgorithmProvider(alg, 0);
    return st == 0;
}

static bool RecvAll(SOCKET s, void* buf, size_t n) {
    char* p = (char*)buf;
    while (n) {
        int r = recv(s, p, (int)std::min<size_t>(n, 1 << 20), 0);
        if (r <= 0) return false;
        p += r; n -= r;
    }
    return true;
}

static bool SendAll(SOCKET s, const char* p, size_t n) {
    while (n) {
        int r = send(s, p, (int)n, 0);
        if (r <= 0) return false;
        p += r; n -= r;
    }
    return true;
}

static bool SendFrame(Conn& c, int op, const std::string& payload) {
    std::string h;
    h += (char)(0x80 | op);
    size_t n = payload.size();
    if (n < 126) h += (char)n;
    else if (n < 65536) { h += (char)126; h += (char)(n >> 8); h += (char)(n & 255); }
    else { h += (char)127; for (int i = 7; i >= 0; --i) h += (char)((uint64_t)n >> (i * 8) & 255); }
    std::lock_guard lk(c.sendMx);
    return SendAll(c.s, h.data(), h.size()) && SendAll(c.s, payload.data(), payload.size());
}

static std::string Header(const std::string& req, const char* name) {
    std::string l = util::ToLower(req), key = std::string("\r\n") + util::ToLower(name) + ":";
    auto p = l.find(key);
    if (p == std::string::npos) return {};
    p += key.size();
    auto e = req.find("\r\n", p);
    std::string v = req.substr(p, e == std::string::npos ? std::string::npos : e - p);
    while (!v.empty() && v.front() == ' ') v.erase(v.begin());
    while (!v.empty() && (v.back() == ' ' || v.back() == '\r')) v.pop_back();
    return v;
}

static std::string BrowserFromUa(const std::string& ua) {
    if (ua.find("OPRGX") != std::string::npos || ua.find("Opera GX") != std::string::npos) return "Opera GX";
    if (ua.find("OPR/") != std::string::npos) return "Opera";
    if (ua.find("Edg/") != std::string::npos) return "Edge";
    if (ua.find("Vivaldi") != std::string::npos) return "Vivaldi";
    if (ua.find("Chrome/") != std::string::npos) return "Chrome";
    return "Browser";
}

// ------------------------------------------------------------------ messages
static void OnMessage(Conn& c, const std::string& text) {
    json m = json::parse(text, nullptr, false);
    if (m.is_discarded() || !m.is_object()) return;
    std::string type = m.value("type", "");
    if (type == "ping") { SendFrame(c, 1, R"({"type":"pong"})"); return; }
    if (type == "hello") {
        c.browser = BrowserFromUa(m.value("ua", ""));
        util::Log("browserlink: extension %s connected from %s", m.value("version", "?").c_str(), c.browser.c_str());
        return;
    }
    if (type == "log") { util::Log("browserlink: %s", m.value("msg", "").c_str()); return; }
    int64_t key = ((int64_t)c.id << 32) | (uint32_t)m.value("tab", 0);
    if (type == "gone") {
        std::lock_guard lk(g_mx);
        auto& t = g_state.tabs;
        t.erase(std::remove_if(t.begin(), t.end(), [&](const Tab& x) { return x.key == key; }), t.end());
        return;
    }
    if (type != "state") return;

    Tab tab;
    tab.key = key;
    tab.browser = c.browser.empty() ? "Browser" : c.browser;
    tab.updated = media::Now();
    tab.site = m.value("site", "ytmusic");
    tab.queueOpen = m.value("queueOpen", true);
    if (m.contains("queue") && m["queue"].is_array())
        for (auto& q : m["queue"]) {
            if (!q.is_object()) continue;
            QItem it;
            it.index = q.value("i", 0);
            it.id = q.value("id", ""); it.title = q.value("title", ""); it.artist = q.value("artist", "");
            it.dur = q.value("dur", ""); it.thumb = q.value("thumb", ""); it.cur = q.value("cur", false);
            tab.queue.push_back(std::move(it));
        }
    if (m.contains("playlists") && m["playlists"].is_array())
        for (auto& p : m["playlists"]) {
            if (!p.is_object()) continue;
            tab.playlists.push_back({ p.value("id", ""), p.value("title", ""), p.value("sub", "") });
        }
    for (size_t i = 0; i < tab.queue.size() && i < 80; ++i) media::RequestUrlArt(tab.queue[i].thumb);

    std::lock_guard lk(g_mx);
    bool found = false;
    for (auto& t : g_state.tabs)
        if (t.key == key) {
            if (t.queue.size() != tab.queue.size() || t.playlists.size() != tab.playlists.size())
                util::Log("browserlink: tab %lld queue=%d playlists=%d guide=%d%s", (long long)(key & 0xffffffff), (int)tab.queue.size(),
                          (int)tab.playlists.size(), m.value("guide", -1), m.contains("error") ? (" error=" + m.value("error", "")).c_str() : "");
            t = std::move(tab);
            found = true;
            break;
        }
    if (!found) {
        util::Log("browserlink: new tab %lld queue=%d playlists=%d guide=%d", (long long)(key & 0xffffffff), (int)tab.queue.size(),
                  (int)tab.playlists.size(), m.value("guide", -1));
        g_state.tabs.push_back(std::move(tab));
    }
}

// ------------------------------------------------------------------ connection
static void Serve(std::shared_ptr<Conn> c) {
    SOCKET s = c->s;
    DWORD tmo = 75000;   // the extension pings every 20 s; silence this long = gone
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tmo, sizeof tmo);

    // HTTP upgrade request
    std::string req;
    char buf[2048];
    while (req.find("\r\n\r\n") == std::string::npos && req.size() < 16384) {
        int r = recv(s, buf, sizeof buf, 0);
        if (r <= 0) break;
        req.append(buf, r);
    }
    std::string origin = Header(req, "Origin"), wsKey = Header(req, "Sec-WebSocket-Key");
    std::string want1 = std::string("chrome-extension://") + kExtensionId, want2 = std::string("extension://") + kExtensionId;
    bool ok = !wsKey.empty() && util::ToLower(Header(req, "Upgrade")) == "websocket" && (origin == want1 || origin == want2);
    if (!ok) {
        if (!req.empty()) util::Log("browserlink: refused connection (origin '%s')", origin.c_str());
        const char* no = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        SendAll(s, no, strlen(no));
        closesocket(s);
        c->alive = false;
        return;
    }
    unsigned char sha[20];
    Sha1(wsKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", sha);
    std::string resp = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
                       Base64(sha, 20) + "\r\n\r\n";
    if (!SendAll(s, resp.data(), resp.size())) { closesocket(s); c->alive = false; return; }
    { std::lock_guard lk(g_mx); g_state.connections++; }

    std::string msg;
    while (g_run) {
        unsigned char h[2];
        if (!RecvAll(s, h, 2)) break;
        int op = h[0] & 0x0f;
        bool fin = (h[0] & 0x80) != 0, masked = (h[1] & 0x80) != 0;
        uint64_t len = h[1] & 0x7f;
        if (len == 126) { unsigned char e[2]; if (!RecvAll(s, e, 2)) break; len = (e[0] << 8) | e[1]; }
        else if (len == 127) { unsigned char e[8]; if (!RecvAll(s, e, 8)) break; len = 0; for (int i = 0; i < 8; ++i) len = len << 8 | e[i]; }
        if (!masked || len > (8u << 20)) break;   // clients must mask; 8 MB cap
        unsigned char mk[4];
        if (!RecvAll(s, mk, 4)) break;
        std::string pl((size_t)len, '\0');
        if (len && !RecvAll(s, pl.data(), (size_t)len)) break;
        for (size_t i = 0; i < pl.size(); ++i) pl[i] ^= mk[i & 3];

        if (op == 8) { SendFrame(*c, 8, ""); break; }           // close
        if (op == 9) { SendFrame(*c, 10, pl); continue; }       // ping -> pong
        if (op == 10) continue;
        if (op == 1 || op == 0) {
            msg += pl;
            if (msg.size() > (8u << 20)) break;
            if (fin) { try { OnMessage(*c, msg); } catch (...) {} msg.clear(); }
        }
    }
    closesocket(s);
    c->alive = false;
    std::lock_guard lk(g_mx);
    g_state.connections--;
    int64_t hi = (int64_t)c->id << 32;
    auto& t = g_state.tabs;
    t.erase(std::remove_if(t.begin(), t.end(), [&](const Tab& x) { return (x.key & ~0xffffffffLL) == hi; }), t.end());
    g_conns.erase(c->id);
    util::Log("browserlink: %s disconnected", c->browser.c_str());
}

static void Listener() {
    WSADATA wd;
    WSAStartup(MAKEWORD(2, 2), &wd);
    for (int p : kPorts) {
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        BOOL excl = TRUE;
        setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons((u_short)p);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // never reachable from the network
        if (bind(s, (sockaddr*)&a, sizeof a) == 0 && listen(s, 8) == 0) {
            g_listen = s;
            std::lock_guard lk(g_mx);
            g_state.listening = true;
            g_state.port = p;
            break;
        }
        closesocket(s);
    }
    if (g_listen == INVALID_SOCKET) { util::Log("browserlink: no free port"); WSACleanup(); return; }
    util::Log("browserlink: listening on 127.0.0.1:%d", g_state.port);

    while (g_run) {
        fd_set rd; FD_ZERO(&rd); FD_SET(g_listen, &rd);
        timeval tv{ 0, 300000 };
        if (select(0, &rd, nullptr, nullptr, &tv) <= 0) continue;
        SOCKET cs = accept(g_listen, nullptr, nullptr);
        if (cs == INVALID_SOCKET) continue;
        auto c = std::make_shared<Conn>();
        c->s = cs;
        {
            std::lock_guard lk(g_mx);
            c->id = g_nextConn++;
            g_conns[c->id] = c;
            g_workers.emplace_back(Serve, c);
        }
    }
    closesocket(g_listen);
    g_listen = INVALID_SOCKET;
    std::vector<std::thread> workers;
    {
        std::lock_guard lk(g_mx);
        for (auto& [id, c] : g_conns) { shutdown(c->s, SD_BOTH); }
        workers.swap(g_workers);
    }
    for (auto& w : workers) if (w.joinable()) w.join();
    WSACleanup();
}

void Start() {
    if (g_run) return;
    g_run = true;
    g_listener = std::thread(Listener);
    // Keep an unpacked copy the user already loaded up to date (the browser picks it up on its next start
    // or when "Reload" is pressed on the extensions page).
    std::error_code ec;
    if (fs::exists(util::AppDir() / L"MusicLink" / L"manifest.json", ec)) {
        std::string have, want;
        util::ReadFileBytes(util::AppDir() / L"MusicLink" / L"manifest.json", have);
        if (HRSRC r = FindResourceW(nullptr, L"EXT_MANIFEST", RT_RCDATA))
            if (HGLOBAL g = LoadResource(nullptr, r)) want.assign((const char*)LockResource(g), SizeofResource(nullptr, r));
        if (!want.empty() && have != want) {
            fs::path d; std::string err;
            if (WriteExtension(d, err)) util::Log("browserlink: updated the extension files in %s", util::Narrow(d.wstring()).c_str());
        }
    }
}

void Stop() {
    if (!g_run) return;
    g_run = false;
    if (g_listener.joinable()) g_listener.join();
    std::lock_guard lk(g_mx);
    g_state = {};
    g_conns.clear();
}

// ------------------------------------------------------------------ commands
static void SendTo(int64_t tab, json m) {
    std::shared_ptr<Conn> c;
    {
        std::lock_guard lk(g_mx);
        auto it = g_conns.find((int)(tab >> 32));
        if (it == g_conns.end()) return;
        c = it->second;
    }
    m["tab"] = (int)(tab & 0xffffffff);
    if (c->alive) SendFrame(*c, 1, m.dump());
}

void PlayQueue(int64_t tab, int index, const std::string& videoId) {
    SendTo(tab, { { "type", "play" }, { "index", index }, { "videoId", videoId } });
    // optimistic: highlight the pick right away
    std::lock_guard lk(g_mx);
    for (auto& t : g_state.tabs)
        if (t.key == tab) for (auto& q : t.queue) q.cur = q.index == index;
}

void OpenQueue(int64_t tab) { SendTo(tab, { { "type", "openQueue" } }); }

void PlayPlaylist(int64_t tab, const std::string& id, bool shuffle) {
    SendTo(tab, { { "type", "playlist" }, { "id", id }, { "shuffle", shuffle } });
}

// ------------------------------------------------------------------ extension files
bool WriteExtension(fs::path& dir, std::string& err) {
    struct F { const wchar_t* res; const wchar_t* name; };
    static const F files[] = {
        { L"EXT_MANIFEST", L"manifest.json" }, { L"EXT_BACKGROUND", L"background.js" }, { L"EXT_BRIDGE", L"bridge.js" },
        { L"EXT_PAGE", L"page.js" }, { L"EXT_SPOTIFY", L"spotify.js" }, { L"EXT_ICON", L"icon128.png" },
    };
    dir = util::AppDir() / L"MusicLink";
    if (!util::MakeDirs(dir)) { err = "Couldn't create " + util::Narrow(dir.wstring()); return false; }
    for (auto& f : files) {
        HRSRC r = FindResourceW(nullptr, f.res, RT_RCDATA);
        HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
        const char* p = g ? (const char*)LockResource(g) : nullptr;
        if (!p) { err = "Extension file missing from Noirstrap.exe"; return false; }
        if (!util::WriteFileBytes(dir / f.name, std::string(p, SizeofResource(nullptr, r)))) {
            err = "Couldn't write " + util::Narrow(f.name);
            return false;
        }
    }
    return true;
}

}
