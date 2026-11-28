#include "Protocol.h"
#include "Config.h"
#include "Util.h"
#include <shlobj.h>

namespace protocol {

static const wchar_t* kSchemes[] = { L"roblox-player", L"roblox" };

static std::wstring BaseKey(const wchar_t* scheme) { return util::RegSoftware() + L"Classes\\" + scheme; }
static std::wstring CmdKey(const wchar_t* scheme) { return BaseKey(scheme) + L"\\shell\\open\\command"; }

static std::wstring OurCommand() {
    return L"\"" + util::ExePath().wstring() + L"\" -player \"%1\"";
}

// First path in a shell command line: "C:\x\y.exe" -player "%1"  ->  C:\x\y.exe
static std::wstring CommandExe(const std::wstring& cmd) {
    if (cmd.empty()) return {};
    if (cmd[0] == L'"') {
        auto e = cmd.find(L'"', 1);
        return e == std::wstring::npos ? cmd.substr(1) : cmd.substr(1, e - 1);
    }
    auto sp = cmd.find(L' ');
    return sp == std::wstring::npos ? cmd : cmd.substr(0, sp);
}

static std::wstring CurrentCommand() {
    std::wstring cur;
    util::RegReadString(HKEY_CURRENT_USER, CmdKey(L"roblox-player"), L"", cur);
    return cur;
}

bool IsDefault() {
    std::wstring exe = CommandExe(CurrentCommand());
    if (exe.empty()) return false;
    std::error_code ec;
    return fs::equivalent(exe, util::ExePath(), ec);
}

bool Register(std::string& err) {
    auto& c = config::Get();
    std::wstring cur;
    if (util::RegReadString(HKEY_CURRENT_USER, CmdKey(L"roblox-player"), L"", cur) &&
        util::ToLower(util::Narrow(cur)).find("noirstrap") == std::string::npos)
        c.prevPlayerCmd = util::Narrow(cur);
    if (util::RegReadString(HKEY_CURRENT_USER, CmdKey(L"roblox"), L"", cur) &&
        util::ToLower(util::Narrow(cur)).find("noirstrap") == std::string::npos)
        c.prevRobloxCmd = util::Narrow(cur);
    config::Save();

    std::wstring exe = util::ExePath().wstring();
    for (auto s : kSchemes) {
        bool ok = util::RegWriteString(HKEY_CURRENT_USER, BaseKey(s), L"", L"URL: Roblox Protocol") &&
                  util::RegWriteString(HKEY_CURRENT_USER, BaseKey(s), L"URL Protocol", L"") &&
                  util::RegWriteString(HKEY_CURRENT_USER, BaseKey(s) + L"\\DefaultIcon", L"", L"\"" + exe + L"\",0") &&
                  util::RegWriteString(HKEY_CURRENT_USER, CmdKey(s), L"", OurCommand());
        if (!ok) { err = "Couldn't write registry keys."; return false; }
    }
    if (!util::Sandboxed()) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    util::Log("registered as roblox-player handler");
    return true;
}

bool Restore(std::string& err) {
    auto& c = config::Get();
    if (c.prevPlayerCmd.empty()) { err = "No previous launcher was recorded."; return false; }
    if (!PreviousHandlerInstalled()) { err = PreviousHandlerName() + " isn't installed anymore."; return false; }
    util::RegWriteString(HKEY_CURRENT_USER, CmdKey(L"roblox-player"), L"", util::Widen(c.prevPlayerCmd));
    util::RegWriteString(HKEY_CURRENT_USER, CmdKey(L"roblox"), L"",
                         util::Widen(c.prevRobloxCmd.empty() ? c.prevPlayerCmd : c.prevRobloxCmd));
    std::wstring prevExe = CommandExe(util::Widen(c.prevPlayerCmd));
    if (!prevExe.empty())
        for (auto s : kSchemes)
            util::RegWriteString(HKEY_CURRENT_USER, BaseKey(s) + L"\\DefaultIcon", L"", L"\"" + prevExe + L"\",0");
    if (!util::Sandboxed()) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
}

void Unregister() {
    if (!IsDefault()) return;
    std::string err;
    std::error_code ec;
    std::wstring prevExe = CommandExe(util::Widen(config::Get().prevPlayerCmd));
    if (!prevExe.empty() && fs::exists(prevExe, ec)) { Restore(err); return; }
    for (auto s : kSchemes) RegDeleteTreeW(HKEY_CURRENT_USER, BaseKey(s).c_str());
    if (!util::Sandboxed()) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

static std::string NameOf(const std::wstring& cmd) {
    if (cmd.empty()) return "nothing";
    std::string l = util::ToLower(util::Narrow(cmd));
    if (l.find("noirstrap") != std::string::npos) return "Noirstrap";
    if (l.find("fishstrap") != std::string::npos) return "Fishstrap";
    if (l.find("bloxstrap") != std::string::npos) return "Bloxstrap";
    if (l.find("roblox") != std::string::npos) return "Roblox's own launcher";
    return "another launcher";
}

std::string PreviousHandlerName() {
    std::string cmd = config::Get().prevPlayerCmd;
    if (cmd.empty()) return {};
    std::string n = NameOf(util::Widen(cmd));
    return n == "Roblox's own launcher" ? "Roblox" : n;
}

std::string CurrentHandlerName() { return NameOf(CurrentCommand()); }

bool PreviousHandlerInstalled() {
    std::wstring exe = CommandExe(util::Widen(config::Get().prevPlayerCmd));
    std::error_code ec;
    return !exe.empty() && fs::exists(exe, ec);
}

void ForgetPrevious() {
    auto& c = config::Get();
    util::Log("previous launcher (%s) is gone; forgetting it", c.prevPlayerCmd.c_str());
    c.prevPlayerCmd.clear();
    c.prevRobloxCmd.clear();
    config::Save();
}

void AutoRegisterIfNeeded() {
    std::wstring cur = CurrentCommand();
    std::wstring exe = CommandExe(cur);
    std::error_code ec;
    bool missing = cur.empty() || exe.empty() || !fs::exists(exe, ec);
    bool oldNoir = !missing && util::ToLower(util::Narrow(exe)).find("noirstrap") != std::string::npos && !IsDefault();
    if (missing || oldNoir) {
        std::string err;
        util::Log("auto-registering roblox links (%s)", missing ? "no working handler" : "Noirstrap moved");
        Register(err);
    }
}

}
