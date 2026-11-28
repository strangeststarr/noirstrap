#include "Tweaks.h"
#include "Util.h"
#include <nlohmann/json.hpp>
#include <regex>
#include <algorithm>

using nlohmann::json;

namespace tweaks {

std::string BuildFlagsJson(const Config& c, std::string* customErr) {
    json j = json::object();
    auto B = [&](const char* k) { j[k] = "True"; };
    auto I = [&](const char* k, int v) { j[k] = std::to_string(v); };

    // FPS: Roblox's allowlist (Sept 2025) dropped this flag, so the real unlock is the
    // in-game FramerateCap written by ApplyGlobalSettings. Kept for clients that still read it.
    if (c.fpsUnlock) I("DFIntTaskSchedulerTargetFps", c.fpsCap <= 0 ? 9999 : c.fpsCap);

    switch (c.renderer) {
        case 1: B("FFlagDebugGraphicsPreferD3D11"); break;
        case 2: B("FFlagDebugGraphicsPreferVulkan"); break;
        case 3: B("FFlagDebugGraphicsPreferOpenGL"); break;
    }
    if (c.qualityOverride) I("DFIntDebugFRMQualityLevelOverride", std::clamp(c.qualityLevel, 1, 21));
    if (c.textureQuality >= 0) { B("DFFlagTextureQualityOverrideEnabled"); I("DFIntTextureQualityOverride", c.textureQuality); }
    if (c.msaa >= 0) I("FIntDebugForceMSAASamples", c.msaa);
    if (c.lowMeshLod) {
        I("DFIntCSGLevelOfDetailSwitchingDistance", 0);
        I("DFIntCSGLevelOfDetailSwitchingDistanceL12", 0);
        I("DFIntCSGLevelOfDetailSwitchingDistanceL23", 0);
        I("DFIntCSGLevelOfDetailSwitchingDistanceL34", 0);
    }
    if (c.noGrass) { I("FIntFRMMinGrassDistance", 0); I("FIntFRMMaxGrassDistance", 0); I("FIntGrassMovementReducedMotionFactor", 0); }
    if (c.graySky) B("FFlagDebugSkyGray");
    if (c.pauseVoxelizer) B("DFFlagDebugPauseVoxelizer");
    if (c.disableDpiScale) B("DFFlagDisableDPIScale");
    if (c.exclusiveFullscreen) j["FFlagHandleAltEnterFullscreenManually"] = "False";

    // User flags override everything above
    std::string trimmed = c.customFlags;
    trimmed.erase(0, trimmed.find_first_not_of(" \t\r\n"));
    if (!trimmed.empty()) {
        try {
            json custom = json::parse(c.customFlags);
            if (custom.is_object()) for (auto& [k, v] : custom.items()) j[k] = v;
            else if (customErr) *customErr = "Custom flags must be a JSON object { ... }";
        } catch (const std::exception& e) {
            if (customErr) *customErr = e.what();
        }
    }
    return j.dump(2);
}

bool ApplyFlags(const fs::path& versionDir, const Config& c) {
    std::string err;
    std::string s = BuildFlagsJson(c, &err);
    if (!err.empty()) util::Log("custom flags ignored: %s", err.c_str());
    return util::WriteFileBytes(versionDir / L"ClientSettings" / L"ClientAppSettings.json", s);
}

void ApplyTextureStrip(const fs::path& versionDir, bool strip) {
    std::error_code ec;
    fs::path tex = versionDir / L"PlatformContent" / L"pc" / L"textures";
    fs::path bak = versionDir / L"PlatformContent" / L"pc" / L"textures.noir-backup";
    if (!fs::exists(tex, ec)) return;

    if (strip) {
        fs::create_directories(bak, ec);
        for (auto& e : fs::directory_iterator(tex, ec)) {
            if (!e.is_directory()) continue;
            std::string name = util::ToLower(util::Narrow(e.path().filename().wstring()));
            if (name == "sky" || name == "ui") continue; // keep skybox + UI icons; material folders go
            fs::rename(e.path(), bak / e.path().filename(), ec);
            if (ec) util::Log("strip: couldn't move %s: %s", name.c_str(), ec.message().c_str());
        }
    } else if (fs::exists(bak, ec)) {
        for (auto& e : fs::directory_iterator(bak, ec)) fs::rename(e.path(), tex / e.path().filename(), ec);
        fs::remove_all(bak, ec);
    }
}

static void SetXmlValue(std::string& xml, const char* tag, const char* name, const std::string& value) {
    // <int name="FramerateCap">60</int>
    std::regex re(std::string("(<") + tag + " name=\"" + name + "\">)([^<]*)(</" + tag + ">)");
    if (std::regex_search(xml, re)) xml = std::regex_replace(xml, re, "$01" + value + "$03");
}

void ApplyGlobalSettings(const Config& c) {
    fs::path p = util::RobloxLocalDir() / L"GlobalBasicSettings_13.xml";
    std::string xml;
    if (!util::ReadFileBytes(p, xml) || xml.empty()) return;
    std::string before = xml;

    if (c.fpsUnlock) SetXmlValue(xml, "int", "FramerateCap", std::to_string(c.fpsCap <= 0 ? 9999 : c.fpsCap));
    if (c.forceLowGraphicsSetting) {
        SetXmlValue(xml, "token", "SavedQualityLevel", "1");
        SetXmlValue(xml, "int", "GraphicsQualityLevel", "1");
        SetXmlValue(xml, "int", "QualityResetLevel", "1");
    }
    if (xml != before && !util::WriteFileBytes(p, xml)) util::Log("couldn't write GlobalBasicSettings");
}

void ApplyGpuPreference(const fs::path& exe, bool highPerf) {
    if (util::Sandboxed()) return;
    const wchar_t* key = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";
    if (highPerf) {
        util::RegWriteString(HKEY_CURRENT_USER, key, exe.wstring(), L"GpuPreference=2;");
    } else {
        HKEY h;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_SET_VALUE, &h) == ERROR_SUCCESS) {
            RegDeleteValueW(h, exe.c_str());
            RegCloseKey(h);
        }
    }
}

}
