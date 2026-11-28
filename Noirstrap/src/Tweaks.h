#pragma once
#include "Config.h"
#include <string>
#include <filesystem>

namespace tweaks {

// Builds the ClientAppSettings.json content from config (+ user custom flags).
std::string BuildFlagsJson(const Config& c, std::string* customErr = nullptr);

// Writes ClientSettings/ClientAppSettings.json into the version folder.
bool ApplyFlags(const std::filesystem::path& versionDir, const Config& c);

// Moves material textures out (or restores them) depending on c.stripTextures.
void ApplyTextureStrip(const std::filesystem::path& versionDir, bool strip);

// Edits %LOCALAPPDATA%\Roblox\GlobalBasicSettings_13.xml (frame cap, graphics quality).
// Only safe while no Roblox client is running (the client rewrites it on exit).
void ApplyGlobalSettings(const Config& c);

// HKCU DirectX GPU preference for the player exe.
void ApplyGpuPreference(const std::filesystem::path& exe, bool highPerf);

}
