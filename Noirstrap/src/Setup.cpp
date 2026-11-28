#include "Setup.h"
#include "Util.h"
#include "Config.h"
#include "Protocol.h"
#include "SysMonitor.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <objbase.h>
#pragma comment(lib, "version.lib")
#pragma comment(lib, "bcrypt.lib")
#include <bcrypt.h>
#include <algorithm>
#include <objidl.h>
#include <shlwapi.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shlwapi.lib")
#include <thread>
#include <mutex>

namespace setup {

fs::path InstalledExe() { return util::AppDir() / L"Noirstrap.exe"; }

bool RunningInstalledCopy() {
    std::error_code ec;
    return fs::exists(InstalledExe(), ec) && fs::equivalent(util::ExePath(), InstalledExe(), ec);
}

static std::wstring UninstallKey() { return util::RegSoftware() + L"Microsoft\\Windows\\CurrentVersion\\Uninstall\\Noirstrap"; }

static bool MakeShortcut(const fs::path& lnk, const fs::path& target, const wchar_t* desc) {
    std::error_code ec;
    fs::create_directories(lnk.parent_path(), ec);
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) return false;
    sl->SetPath(target.c_str());
    sl->SetWorkingDirectory(target.parent_path().c_str());
    sl->SetDescription(desc);
    sl->SetIconLocation(target.c_str(), 0);
    IPersistFile* pf = nullptr;
    bool ok = false;
    if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) { ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE)); pf->Release(); }
    sl->Release();
    return ok;
}

static void WriteDword(const std::wstring& key, const wchar_t* name, DWORD v) {
    HKEY h;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(h, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v);
        RegCloseKey(h);
    }
}

// After the exe is replaced, Explorer keeps showing the icon it cached for the old one (same
// path). Tell it the exe and our shortcuts changed so the desktop, Start and taskbar redraw.
void RefreshIcons() {
    if (util::Sandboxed()) return;
    fs::path exe = InstalledExe();
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, exe.c_str(), nullptr);
    std::error_code ec;
    for (fs::path lnk : { util::DesktopDir() / L"Noirstrap.lnk", util::StartMenuDir() / L"Noirstrap.lnk" })
        if (fs::exists(lnk, ec)) {
            MakeShortcut(lnk, exe, L"Noirstrap - Roblox bootstrapper");   // rewritten, so its cached icon is dropped
            SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, lnk.c_str(), nullptr);
        }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, nullptr, nullptr);
}

void RefreshRegistration() {
    if (!RunningInstalledCopy()) return;
    fs::path exe = InstalledExe();
    std::wstring k = UninstallKey();
    std::wstring q = L"\"" + exe.wstring() + L"\"";
    util::RegWriteString(HKEY_CURRENT_USER, k, L"DisplayName", L"Noirstrap");
    util::RegWriteString(HKEY_CURRENT_USER, k, L"DisplayVersion", util::Widen(kVersion));
    util::RegWriteString(HKEY_CURRENT_USER, k, L"Publisher", L"Noirstrap");
    util::RegWriteString(HKEY_CURRENT_USER, k, L"DisplayIcon", exe.wstring() + L",0");
    util::RegWriteString(HKEY_CURRENT_USER, k, L"InstallLocation", util::AppDir().wstring());
    util::RegWriteString(HKEY_CURRENT_USER, k, L"UninstallString", q + L" --uninstall");
    util::RegWriteString(HKEY_CURRENT_USER, k, L"QuietUninstallString", q + L" --uninstall --quiet");
    WriteDword(k, L"NoModify", 1);
    WriteDword(k, L"NoRepair", 1);
    std::error_code ec;
    WriteDword(k, L"EstimatedSize", (DWORD)(fs::file_size(exe, ec) / 1024 + 230 * 1024)); // + Roblox client
    fs::path startLnk = util::StartMenuDir() / L"Noirstrap.lnk";
    if (!fs::exists(startLnk, ec)) MakeShortcut(startLnk, exe, L"Noirstrap - Roblox bootstrapper");
}

// ------------------------------------------------------------------ versions
std::string FileVersion(const fs::path& exe) {
    DWORD dummy = 0, n = GetFileVersionInfoSizeW(exe.c_str(), &dummy);
    if (!n) return {};
    std::string buf(n, '\0');
    if (!GetFileVersionInfoW(exe.c_str(), 0, n, buf.data())) return {};
    VS_FIXEDFILEINFO* fi = nullptr; UINT len = 0;
    if (!VerQueryValueW(buf.data(), L"\\", (void**)&fi, &len) || !fi || len < sizeof *fi) return {};
    char v[48];
    snprintf(v, sizeof v, "%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS), HIWORD(fi->dwFileVersionLS));
    return v;
}

int CompareVersions(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return a.empty() == b.empty() ? 0 : a.empty() ? -1 : 1;
    int x[3] = {}, y[3] = {};
    sscanf_s(a.c_str(), "%d.%d.%d", &x[0], &x[1], &x[2]);
    sscanf_s(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; ++i) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

UpdatePlan PlanUpdate() {
    UpdatePlan p;
    std::error_code ec;
    if (RunningInstalledCopy() || !fs::exists(InstalledExe(), ec)) return p;
    p.from = FileVersion(InstalledExe());
    p.to = kVersion;
    int c = CompareVersions(p.to, p.from);
    if (c < 0) { p.what = Handover::UseInstalled; return p; }
    if (c == 0) {
        std::string a, b;
        if (util::ReadFileBytes(util::ExePath(), a) && util::ReadFileBytes(InstalledExe(), b) && a == b) return p;   // identical: plain hand-over
        p.sameVersion = true;
    }
    p.what = Handover::Update;
    return p;
}

// ------------------------------------------------------------------ updater steps
static const wchar_t* MainClass() { return util::Sandboxed() ? L"NoirstrapWnd.Sandbox" : L"NoirstrapWnd"; }

DWORD RunningPid(HWND* wnd) {
    HWND w = FindWindowW(MainClass(), nullptr);
    DWORD pid = 0;
    if (w) GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId()) pid = 0;
    if (wnd) *wnd = pid ? w : nullptr;
    return pid;
}

bool CloseRunning(DWORD timeoutMs) {
    HWND w = nullptr;
    DWORD pid = RunningPid(&w);
    if (!pid) return true;
    util::Log("update: asking the running Noirstrap (pid %lu) to quit", pid);
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
    PostMessageW(w, WM_APP + 20, 0, 0);       // same request the uninstaller sends: it saves and puts the gamma back
    bool gone = !h || WaitForSingleObject(h, timeoutMs) == WAIT_OBJECT_0;
    if (!gone) {
        // Hung (or a build that ignores the request): end it so the update can go on.
        util::Log("update: pid %lu didn't quit in %lu ms, ending it", pid, timeoutMs);
        TerminateProcess(h, 0);
        gone = WaitForSingleObject(h, 3000) == WAIT_OBJECT_0;
    }
    if (h) CloseHandle(h);
    return gone;
}

bool PlaceExe(std::string& err) {
    fs::path src = util::ExePath(), dst = InstalledExe();
    fs::path tmp = dst; tmp += L".new";
    fs::path old = dst.parent_path() / L"Noirstrap.old.exe";
    std::error_code ec;
    for (int i = 0; i < 6; ++i) {   // the old process may take a moment to let go of the file
        if (CopyFileW(src.c_str(), tmp.c_str(), FALSE)) {
            if (MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING)) { util::Log("update: placed %s", util::Narrow(dst.wstring()).c_str()); return true; }
            // Still locked (something has it open): a running exe can be renamed, so move it aside.
            fs::remove(old, ec);
            if (MoveFileExW(dst.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                if (MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                    util::Log("update: placed %s (old one moved aside)", util::Narrow(dst.wstring()).c_str());
                    return true;
                }
                MoveFileExW(old.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING);   // never leave the install without an exe
            }
        }
        Sleep(400);
    }
    DWORD e = GetLastError();
    fs::remove(tmp, ec);
    char msg[160]; snprintf(msg, sizeof msg, "Windows wouldn't let Noirstrap replace its file (error %lu).", e);
    err = msg;
    util::Log("update: %s", msg);
    return false;
}

bool LaunchInstalled(const std::wstring& args) {
    fs::path dst = InstalledExe();
    std::wstring cmd = L"\"" + dst.wstring() + L"\" " + args;
    STARTUPINFOW si{ sizeof si };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(dst.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dst.parent_path().c_str(), &si, &pi)) {
        util::Log("setup: starting %s failed (%lu)", util::Narrow(dst.wstring()).c_str(), GetLastError());
        return false;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool InstallAndRelaunch(const std::wstring& args) {
    if (RunningInstalledCopy()) return false;
    fs::path src = util::ExePath(), dst = InstalledExe();
    std::error_code ec;
    bool firstInstall = !fs::exists(dst, ec);
    if (firstInstall) {
        fs::path tmp = dst; tmp += L".new";
        if (!(CopyFileW(src.c_str(), tmp.c_str(), FALSE) && MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING))) {
            util::Log("setup: couldn't install to %s (%lu)", util::Narrow(dst.wstring()).c_str(), GetLastError());
            fs::remove(tmp, ec);
            return false;   // keep running from here
        }
        util::Log("setup: installed to %s", util::Narrow(dst.wstring()).c_str());
        MakeShortcut(util::DesktopDir() / L"Noirstrap.lnk", dst, L"Noirstrap - Roblox bootstrapper");
        MakeShortcut(util::StartMenuDir() / L"Noirstrap.lnk", dst, L"Noirstrap - Roblox bootstrapper");
    }
    // Updates (a different build over an existing install) go through the updater screen in main.cpp;
    // here the installed copy is either brand new, identical, or newer than us.
    if (!LaunchInstalled(args)) { util::Log("setup: continuing from %s", util::Narrow(src.wstring()).c_str()); return false; }
    return true;
}

// ------------------------------------------------------------------ game shortcuts
// PNG (any size) -> 256x256 PNG wrapped in an .ico (Windows reads PNG icons since Vista).
static bool PngToIco(const std::string& png, std::string& ico) {
    using namespace Gdiplus;
    ULONG_PTR tok = 0; GdiplusStartupInput gsi;
    if (GdiplusStartup(&tok, &gsi, nullptr) != Ok) return false;
    bool ok = false;
    {
        IStream* in = SHCreateMemStream((const BYTE*)png.data(), (UINT)png.size());
        Bitmap* src = in ? Bitmap::FromStream(in) : nullptr;
        if (src && src->GetLastStatus() == Ok) {
            Bitmap dst(256, 256, PixelFormat32bppARGB);
            Graphics g(&dst);
            g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            // rounded corners like the app's tiles
            GraphicsPath path; float r = 56;
            path.AddArc(0.f, 0.f, r, r, 180, 90); path.AddArc(256 - r, 0.f, r, r, 270, 90);
            path.AddArc(256 - r, 256 - r, r, r, 0, 90); path.AddArc(0.f, 256 - r, r, r, 90, 90); path.CloseFigure();
            g.SetClip(&path);
            g.DrawImage(src, 0, 0, 256, 256);
            CLSID pngClsid{}; UINT n = 0, sz = 0;
            GetImageEncodersSize(&n, &sz);
            std::string buf(sz, '\0');
            auto* enc = (ImageCodecInfo*)buf.data();
            GetImageEncoders(n, sz, enc);
            for (UINT i = 0; i < n; ++i) if (wcscmp(enc[i].MimeType, L"image/png") == 0) pngClsid = enc[i].Clsid;
            IStream* out = SHCreateMemStream(nullptr, 0);
            if (out && dst.Save(out, &pngClsid, nullptr) == Ok) {
                STATSTG st{}; out->Stat(&st, STATFLAG_NONAME);
                std::string data((size_t)st.cbSize.QuadPart, '\0');
                LARGE_INTEGER zero{}; out->Seek(zero, STREAM_SEEK_SET, nullptr);
                ULONG rd = 0; out->Read(data.data(), (ULONG)data.size(), &rd);
                #pragma pack(push, 1)
                struct Dir { WORD res, type, count; } dir{ 0, 1, 1 };
                struct Ent { BYTE w, h, colors, res; WORD planes, bpp; DWORD size, offset; } ent{ 0, 0, 0, 0, 1, 32, (DWORD)data.size(), sizeof(Dir) + sizeof(Ent) };
                #pragma pack(pop)
                ico.assign((const char*)&dir, sizeof dir);
                ico.append((const char*)&ent, sizeof ent);
                ico += data;
                ok = true;
            }
            if (out) out->Release();
        }
        delete src;
        if (in) in->Release();
    }
    GdiplusShutdown(tok);
    return ok;
}

bool MakeGameShortcut(const std::string& name, const std::string& playUri, const std::string& iconPng, std::string& err) {
    std::wstring file;
    for (wchar_t ch : util::Widen(name)) file += wcschr(L"\\/:*?\"<>|", ch) || ch < 32 ? L' ' : ch;
    while (!file.empty() && (file.back() == L' ' || file.back() == L'.')) file.pop_back();
    if (file.empty()) file = L"Roblox game";
    fs::path exe = RunningInstalledCopy() ? InstalledExe() : util::ExePath();
    fs::path icoPath;
    std::string ico;
    if (!iconPng.empty() && PngToIco(iconPng, ico)) {
        fs::path dir = util::AppDir() / L"Icons";
        util::MakeDirs(dir);
        icoPath = dir / (file + L".ico");
        if (!util::WriteFileBytes(icoPath, ico)) icoPath.clear();
    }
    fs::path lnk = util::DesktopDir() / (file + L".lnk");
    util::MakeDirs(lnk.parent_path());
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) { err = "Windows couldn't make the shortcut."; return false; }
    sl->SetPath(exe.c_str());
    sl->SetArguments(util::Widen(playUri).c_str());
    sl->SetWorkingDirectory(exe.parent_path().c_str());
    sl->SetDescription((L"Play " + util::Widen(name) + L" with Noirstrap").c_str());
    if (!icoPath.empty()) sl->SetIconLocation(icoPath.c_str(), 0); else sl->SetIconLocation(exe.c_str(), 0);
    IPersistFile* pf = nullptr;
    bool ok = false;
    if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) { ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE)); pf->Release(); }
    sl->Release();
    if (!ok) err = "Windows couldn't make the shortcut.";
    else util::Log("setup: game shortcut %s", util::Narrow(lnk.wstring()).c_str());
    return ok;
}

// ------------------------------------------------------------------ fingerprint
static std::mutex g_hashMx;
static std::string g_hash;
static bool g_hashStarted = false;

std::string SelfHash() {
    std::lock_guard lk(g_hashMx);
    if (!g_hashStarted) {
        g_hashStarted = true;
        std::thread([] {
            std::string data, hex;
            if (util::ReadFileBytes(util::ExePath(), data)) {
                BYTE out[32]{};
                if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)data.data(), (ULONG)data.size(), out, 32) == 0) {
                    char b[3];
                    for (BYTE x : out) { snprintf(b, sizeof b, "%02x", x); hex += b; }
                }
            }
            std::lock_guard lk2(g_hashMx);
            g_hash = hex;
        }).detach();
    }
    return g_hash;
}

int Uninstall(bool quiet) {
    if (!quiet && MessageBoxW(nullptr,
            L"Remove Noirstrap from this PC?\n\nThis deletes its shortcuts, settings and the Roblox copy it installed, "
            L"and gives Roblox links back to your previous launcher.",
            L"Uninstall Noirstrap", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return 1;

    // Ask a running Noirstrap to quit first (it holds the gamma ramp / multi-instance lock).
    for (int i = 0; i < 2; ++i) {
        HWND w = FindWindowW(util::Sandboxed() ? L"NoirstrapWnd.Sandbox" : L"NoirstrapWnd", nullptr);
        if (!w) break;
        DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
        if (pid == GetCurrentProcessId()) break;
        PostMessageW(w, WM_APP + 20, 0, 0);
        if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid)) { WaitForSingleObject(h, 5000); CloseHandle(h); }
    }

    config::Load();
    protocol::Unregister();
    std::error_code ec;
    fs::remove(util::DesktopDir() / L"Noirstrap.lnk", ec);
    fs::remove(util::StartMenuDir() / L"Noirstrap.lnk", ec);
    RegDeleteTreeW(HKEY_CURRENT_USER, UninstallKey().c_str());
    HKEY h;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences", 0, KEY_SET_VALUE | KEY_QUERY_VALUE, &h) == ERROR_SUCCESS) {
        // drop the GPU preference entries we added for our Roblox copies
        std::wstring prefix = util::AppDir().wstring();
        wchar_t name[1024]; DWORD i = 0;
        std::vector<std::wstring> kill;
        for (;;) {
            DWORD n = 1024;
            if (RegEnumValueW(h, i++, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            if (_wcsnicmp(name, prefix.c_str(), prefix.size()) == 0) kill.push_back(name);
        }
        for (auto& k : kill) RegDeleteValueW(h, k.c_str());
        RegCloseKey(h);
    }

    // Delete everything we can now; the exe itself goes once this process exits.
    fs::path dir = util::AppDir();
    for (auto& e : fs::directory_iterator(dir, ec))
        if (!fs::equivalent(e.path(), util::ExePath(), ec)) util::RemoveTree(e.path());
    std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 3 > nul & rmdir /s /q \"" + dir.wstring() + L"\"";
    STARTUPINFOW si{ sizeof si }; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, L"C:\\", &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    if (!quiet) MessageBoxW(nullptr, L"Noirstrap was removed.", L"Uninstall Noirstrap", MB_ICONINFORMATION);
    return 0;
}

}
