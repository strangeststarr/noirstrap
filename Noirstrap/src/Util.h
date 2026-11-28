#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <filesystem>
#include <cstdint>

namespace fs = std::filesystem;

namespace util {

std::wstring Widen(const std::string& s);
std::string  Narrow(const std::wstring& s);

fs::path ExePath();

// --sandbox <dir>: every per-user path and HKCU key moves under <dir> / a sandbox key, so
// Noirstrap behaves like on a fresh PC (no Roblox, no previous launcher, no settings).
void SetSandbox(const fs::path& root);
bool Sandboxed();
fs::path LocalAppData();
fs::path DesktopDir();
fs::path StartMenuDir();
std::wstring RegSoftware();   // "Software\\" or the sandbox equivalent, for HKCU
fs::path AppDir();          // %LOCALAPPDATA%\Noirstrap
fs::path RobloxLocalDir();  // %LOCALAPPDATA%\Roblox

bool ReadFileBytes(const fs::path& p, std::string& out);
bool WriteFileBytes(const fs::path& p, const std::string& data);

fs::path LongPath(const fs::path& p);
bool MakeDirs(const fs::path& dir);   // long-path safe create_directories
bool RemoveTree(const fs::path& p);  // long-path safe remove_all (false if anything was in use)
std::string Md5Hex(const void* data, size_t len);
std::string ToLower(std::string s);
std::string FormatBytes(uint64_t bytes);

void Log(const char* fmt, ...);

// Registry helpers (HKCU)
bool RegReadString(HKEY root, const std::wstring& key, const std::wstring& name, std::wstring& out);
bool RegWriteString(HKEY root, const std::wstring& key, const std::wstring& name, const std::wstring& value);

void OpenInExplorer(const fs::path& p);
void OpenUrl(const std::wstring& url);

} // namespace util
