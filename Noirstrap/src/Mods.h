#pragma once
#include "Config.h"
#include <string>
#include <vector>
#include <filesystem>
#include <cstdint>

// Cosmetic mods copied into the Roblox install right before a launch: the mouse cursor and
// the font every Roblox text uses. Roblox's original files are backed up and put back when a
// mod is switched off. Your own cursors / fonts live in %LOCALAPPDATA%\Noirstrap\Mods.
namespace mods {

struct Item {
    std::string id;           // "b:<name>" built-in, "u:<file>" yours
    std::string name;
    std::string group;        // "Neutral", "Cutecore", "Dark", "Yours" / "Clean", "Cute", "Dark", "Gaming", "Yours"
    bool user = false;
};

std::vector<Item> Cursors();
std::vector<Item> Fonts();
std::vector<std::string> CursorGroups();
std::vector<std::string> FontGroups();

// 64x64 RGBA picture of a cursor, exactly what Roblox will get (click point = the centre).
// pointer = the "over something clickable" variant.
bool CursorPixels(const std::string& id, bool pointer, std::vector<uint8_t>& rgba);
// The raw .ttf/.otf bytes (built-in from the exe's resources, yours from disk).
bool FontBytes(const std::string& id, std::string& out);

bool AddCursor(const std::wstring& file, std::string& err);   // png / jpg / bmp / gif / ico
bool AddFont(const std::wstring& file, std::string& err);     // ttf / otf
void Remove(const std::string& id);
std::filesystem::path UserDir();

// Launcher: make the install match the settings (or restore Roblox's own files).
void Apply(const std::filesystem::path& versionDir, const ModsCfg& m);

// --mods-preview <bmp>: all built-in cursors on one sheet (test)
void PreviewSheet(const std::wstring& bmp);

}
