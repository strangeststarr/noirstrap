#include "Util.h"
#include <shlobj.h>
#include <shellapi.h>
#include <bcrypt.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <ctime>
#include <algorithm>

namespace util {

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

fs::path ExePath() {
    wchar_t buf[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return fs::path(buf);
}

static fs::path g_sandbox;

void SetSandbox(const fs::path& root) { g_sandbox = fs::absolute(root); }
bool Sandboxed() { return !g_sandbox.empty(); }

static fs::path Known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    fs::path r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    return r;
}

fs::path LocalAppData() { return Sandboxed() ? g_sandbox / L"LocalAppData" : Known(FOLDERID_LocalAppData); }
fs::path DesktopDir() { return Sandboxed() ? g_sandbox / L"Desktop" : Known(FOLDERID_Desktop); }
fs::path StartMenuDir() { return Sandboxed() ? g_sandbox / L"StartMenu" : Known(FOLDERID_Programs); }
std::wstring RegSoftware() { return Sandboxed() ? L"Software\\NoirstrapSandbox\\" : L"Software\\"; }

fs::path AppDir() {
    fs::path d = LocalAppData() / L"Noirstrap";
    std::error_code ec;
    fs::create_directories(d, ec);
    return d;
}

fs::path RobloxLocalDir() { return LocalAppData() / L"Roblox"; }

bool ReadFileBytes(const fs::path& p, std::string& out) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    _fseeki64(f, 0, SEEK_END);
    long long n = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    out.resize((size_t)std::max(0LL, n));
    size_t got = n > 0 ? fread(out.data(), 1, (size_t)n, f) : 0;
    fclose(f);
    return got == (size_t)n;
}

bool WriteFileBytes(const fs::path& p, const std::string& data) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p; tmp += L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return false;
    size_t w = fwrite(data.data(), 1, data.size(), f);
    fclose(f);
    if (w != data.size()) { fs::remove(tmp, ec); return false; }
    return MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::string Md5Hex(const void* data, size_t len) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    unsigned char digest[16] = {};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, nullptr, 0) != 0) return {};
    BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0);
    // BCryptHashData takes ULONG; feed in chunks for large buffers
    const unsigned char* p = (const unsigned char*)data;
    while (len) {
        ULONG chunk = (ULONG)std::min<size_t>(len, 1u << 30);
        BCryptHashData(h, (PUCHAR)p, chunk, 0);
        p += chunk; len -= chunk;
    }
    BCryptFinishHash(h, digest, 16, 0);
    BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(alg, 0);
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (unsigned char c : digest) { s += hex[c >> 4]; s += hex[c & 15]; }
    return s;
}

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)tolower(c); });
    return s;
}

std::string FormatBytes(uint64_t b) {
    char buf[64];
    if (b >= (1ull << 30)) snprintf(buf, sizeof buf, "%.2f GB", b / double(1ull << 30));
    else if (b >= (1ull << 20)) snprintf(buf, sizeof buf, "%.0f MB", b / double(1ull << 20));
    else snprintf(buf, sizeof buf, "%.0f KB", b / 1024.0);
    return buf;
}

static std::mutex g_logMx;

void Log(const char* fmt, ...) {
    char msg[2048];
    va_list ap; va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    std::lock_guard lk(g_logMx);
    static fs::path logPath = AppDir() / L"noirstrap.log";
    static bool rotated = false;
    if (!rotated) {
        rotated = true;
        std::error_code ec;
        if (fs::exists(logPath, ec) && fs::file_size(logPath, ec) > 2 * 1024 * 1024) fs::remove(logPath, ec);
    }
    FILE* f = _wfopen(logPath.c_str(), L"ab");
    if (!f) return;
    time_t t = time(nullptr); tm lt; localtime_s(&lt, &t);
    fprintf(f, "[%02d:%02d:%02d] %s\r\n", lt.tm_hour, lt.tm_min, lt.tm_sec, msg);
    fclose(f);
    OutputDebugStringA(msg); OutputDebugStringA("\n");
}

bool RegReadString(HKEY root, const std::wstring& key, const std::wstring& name, std::wstring& out) {
    wchar_t buf[4096]; DWORD sz = sizeof buf; DWORD type = 0;
    if (RegGetValueW(root, key.c_str(), name.empty() ? nullptr : name.c_str(), RRF_RT_REG_SZ, &type, buf, &sz) != ERROR_SUCCESS)
        return false;
    out = buf;
    return true;
}

bool RegWriteString(HKEY root, const std::wstring& key, const std::wstring& name, const std::wstring& value) {
    HKEY h;
    if (RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(h, name.empty() ? nullptr : name.c_str(), 0, REG_SZ,
                            (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(h);
    return r == ERROR_SUCCESS;
}

void OpenInExplorer(const fs::path& p) {
    ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenUrl(const std::wstring& url) {
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace util

namespace util {
// \?\ prefix lifts the 260-character MAX_PATH limit for file APIs (Roblox has 64-char file
// names deep in PlatformContent, which overflows on long user names / redirected folders).
fs::path LongPath(const fs::path& p) {
    if (p.native().rfind(L"\\\\?\\", 0) == 0) return p;   // already prefixed
    std::wstring s = fs::absolute(p).lexically_normal().make_preferred().wstring();
    if (s.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + s.substr(2);
    return L"\\\\?\\" + s;
}
}

namespace util {
// create_directories() doesn't cope with \\?\ paths; walk the components with CreateDirectoryW.
bool MakeDirs(const fs::path& dir) {
    std::wstring s = LongPath(dir).wstring();
    // skip the root: \\?\C:\  or  \\?\UNC\server\share\ .
    size_t start = s.rfind(L"\\\\?\\UNC\\", 0) == 0 ? s.find(L'\\', s.find(L'\\', 8) + 1) + 1 : 7;
    for (size_t i = s.find(L'\\', start); ; i = s.find(L'\\', i + 1)) {
        std::wstring part = i == std::wstring::npos ? s : s.substr(0, i);
        if (!CreateDirectoryW(part.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
            DWORD a = GetFileAttributesW(part.c_str());
            if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) return false;
        }
        if (i == std::wstring::npos) break;
    }
    return true;
}
}

namespace util {
bool RemoveTree(const fs::path& p) {
    std::wstring s = LongPath(p).wstring();
    DWORD a = GetFileAttributesW(s.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return true;
    if (!(a & FILE_ATTRIBUTE_DIRECTORY) || (a & FILE_ATTRIBUTE_REPARSE_POINT)) {
        SetFileAttributesW(s.c_str(), FILE_ATTRIBUTE_NORMAL);
        return (a & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(s.c_str()) != 0 : DeleteFileW(s.c_str()) != 0;
    }
    bool ok = true;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((s + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            ok &= RemoveTree(fs::path(s + L"\\" + fd.cFileName));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    ok &= RemoveDirectoryW(s.c_str()) != 0;
    return ok;
}
}
