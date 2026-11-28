#include "Backup.h"
#include "Util.h"
#include "Setup.h"
#include "Lang.h"
#include <nlohmann/json.hpp>

using json = nlohmann::json;

namespace backup {

static const char* kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static std::string B64(const std::string& in) {
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        uint32_t v = ((uint8_t)in[i] << 16) | ((uint8_t)in[i + 1] << 8) | (uint8_t)in[i + 2];
        out += kB64[v >> 18]; out += kB64[(v >> 12) & 63]; out += kB64[(v >> 6) & 63]; out += kB64[v & 63];
    }
    if (i < in.size()) {
        uint32_t v = (uint8_t)in[i] << 16;
        if (i + 1 < in.size()) v |= (uint8_t)in[i + 1] << 8;
        out += kB64[v >> 18]; out += kB64[(v >> 12) & 63];
        out += i + 1 < in.size() ? kB64[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

static bool UnB64(const std::string& in, std::string& out) {
    int map[256]; for (int& m : map) m = -1;
    for (int i = 0; i < 64; ++i) map[(uint8_t)kB64[i]] = i;
    out.clear();
    uint32_t v = 0; int bits = 0;
    for (char ch : in) {
        if (ch == '=') break;
        int d = map[(uint8_t)ch];
        if (d < 0) { if (ch == '\r' || ch == '\n') continue; return false; }
        v = (v << 6) | d; bits += 6;
        if (bits >= 8) { bits -= 8; out += (char)((v >> bits) & 0xFF); }
    }
    return true;
}

// Only Mods\Cursors\<file> and Mods\Fonts\<file>, nothing that climbs out of the data folder.
static bool SafeModPath(const std::string& rel) {
    if (rel.find("..") != std::string::npos || rel.find(':') != std::string::npos) return false;
    if (rel.rfind("Mods/Cursors/", 0) != 0 && rel.rfind("Mods/Fonts/", 0) != 0) return false;
    std::string name = rel.substr(rel.find('/', 5) + 1);
    return !name.empty() && name.find('/') == std::string::npos && name.find('\\') == std::string::npos;
}

bool Export(const fs::path& file, std::string& err) {
    json j;
    j["noirstrapBackup"] = 1;
    j["version"] = setup::kVersion;
    std::string s;
    if (util::ReadFileBytes(util::AppDir() / L"settings.json", s)) j["settings"] = json::parse(s, nullptr, false);
    if (util::ReadFileBytes(util::AppDir() / L"history.json", s)) j["history"] = json::parse(s, nullptr, false);
    json files = json::object();
    std::error_code ec;
    for (const char* sub : { "Cursors", "Fonts" }) {
        fs::path d = util::AppDir() / L"Mods" / util::Widen(sub);
        for (auto& e : fs::directory_iterator(d, ec)) {
            if (!e.is_regular_file(ec) || e.file_size(ec) > 8 * 1024 * 1024) continue;
            if (util::ReadFileBytes(e.path(), s)) files[std::string("Mods/") + sub + "/" + util::Narrow(e.path().filename().wstring())] = B64(s);
        }
    }
    j["files"] = files;
    if (!util::WriteFileBytes(file, j.dump(1))) { err = lang::T("Couldn't save it."); return false; }
    util::Log("backup: exported to %s", util::Narrow(file.wstring()).c_str());
    return true;
}

static bool Load(const fs::path& file, json& j, std::string& err) {
    std::string s;
    if (!util::ReadFileBytes(file, s)) { err = lang::T("Couldn't read that file."); return false; }
    j = json::parse(s, nullptr, false);
    if (j.is_discarded() || !j.is_object() || j.value("noirstrapBackup", 0) != 1 || !j.contains("settings") || !j["settings"].is_object()) {
        err = lang::T("That isn't a Noirstrap backup.");
        return false;
    }
    return true;
}

bool Stage(const fs::path& file, std::string& err) {
    json j;
    if (!Load(file, j, err)) return false;
    if (!util::WriteFileBytes(util::AppDir() / L"restore.pending", j.dump())) { err = lang::T("Couldn't save it."); return false; }
    return true;
}

void ApplyPending() {
    fs::path p = util::AppDir() / L"restore.pending";
    std::error_code ec;
    if (!fs::exists(p, ec)) return;
    json j; std::string err;
    if (Load(p, j, err)) {
        util::WriteFileBytes(util::AppDir() / L"settings.json", j["settings"].dump(1));
        if (j.contains("history") && j["history"].is_object()) util::WriteFileBytes(util::AppDir() / L"history.json", j["history"].dump());
        int n = 0;
        if (j.contains("files") && j["files"].is_object())
            for (auto& [rel, data] : j["files"].items()) {
                std::string bytes;
                if (!data.is_string() || !SafeModPath(rel) || !UnB64(data.get<std::string>(), bytes)) continue;
                fs::path dst = util::AppDir() / fs::path(util::Widen(rel)).make_preferred();
                util::MakeDirs(dst.parent_path());
                if (util::WriteFileBytes(dst, bytes)) ++n;
            }
        util::Log("backup: restored (settings, history, %d mod files)", n);
    } else util::Log("backup: pending restore unreadable (%s)", err.c_str());
    fs::remove(p, ec);
}

}
