#include "Config.h"
#include "Util.h"
#include <nlohmann/json.hpp>

using nlohmann::json;

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(FilterPreset,
    name, exposure, brightness, contrast, gamma, saturation, temperature, builtin)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Profile, setupDone, nickname, lang, musicMini, noticeSeen, lastVersion)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GameProfile, name, enabled, filter, crosshair, overlay, fpsCap)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SpeedrunCfg, enabled, key, runKey, scale, opacity, hints, mode, minutes, popUp, sound)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(CrosshairCfg, enabled, style, color, size, thickness, gap, outline, centerDot, opacity, key)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ReplayCfg, enabled, seconds, quality, fps, audio, key, folder, showCard)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AfkCfg, enabled, mode, holdSec, intervalSec, key, background, nudgeMin, others, othersMin, tapSec, holds)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ModsCfg, cursor, font, userCursorCentered)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(CustomTheme, id, name, bg, mid, fg, contrast)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ThemeCfg, active, custom)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MotionCfg, set, intro, enter, backdrop, speed)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GamesCfg, serverCard, autoReconnect, sameServer, history, profiles, labels, ecoBackground, crashCard, discordJoin, rejoinKey)

// Config has more fields than one NLOHMANN macro takes (63), so the field list is split in two.
void to_json(json& nlohmann_json_j, const Config& nlohmann_json_t) {
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_TO, profile, crosshair, afk, replay, mods, games, theme, motion, speedrun, showStartMenu, hideOnLaunch, multiInstance, renameWindows, backgroundThrottle, exitWhenIdle, autoUpdate, selfUpdate, fpsUnlock, fpsCap, renderer, qualityOverride, qualityLevel, textureQuality, msaa, lowMeshLod, noGrass, graySky, pauseVoxelizer, disableDpiScale, exclusiveFullscreen, stripTextures, forceLowGraphicsSetting, priority, highPerfGpu, overlay, overlayOnlyRoblox, overlayKey, overlayCorner))
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_TO, overlayOpacity, overlayScale, ovCpu, ovGpu, ovRam, ovVram, ovTemps, ovRoblox, ovGraph, ovClock, overlayLocked, overlayFx, overlayFy, music, musicLink, musicKey, musicFx, musicFy, filterFx, filterFy, miniFx, miniFy, filtersEnabled, filterOnlyRoblox, filterKey, activeFilter, filters, discordPresence, discordShowGame, customFlags, prevPlayerCmd, prevRobloxCmd, askedDefault))
}
void from_json(const json& nlohmann_json_j, Config& nlohmann_json_t) {
    const Config nlohmann_json_default_obj{};
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_FROM_WITH_DEFAULT, profile, crosshair, afk, replay, mods, games, theme, motion, speedrun, showStartMenu, hideOnLaunch, multiInstance, renameWindows, backgroundThrottle, exitWhenIdle, autoUpdate, selfUpdate, fpsUnlock, fpsCap, renderer, qualityOverride, qualityLevel, textureQuality, msaa, lowMeshLod, noGrass, graySky, pauseVoxelizer, disableDpiScale, exclusiveFullscreen, stripTextures, forceLowGraphicsSetting, priority, highPerfGpu, overlay, overlayOnlyRoblox, overlayKey, overlayCorner))
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_FROM_WITH_DEFAULT, overlayOpacity, overlayScale, ovCpu, ovGpu, ovRam, ovVram, ovTemps, ovRoblox, ovGraph, ovClock, overlayLocked, overlayFx, overlayFy, music, musicLink, musicKey, musicFx, musicFy, filterFx, filterFy, miniFx, miniFy, filtersEnabled, filterOnlyRoblox, filterKey, activeFilter, filters, discordPresence, discordShowGame, customFlags, prevPlayerCmd, prevRobloxCmd, askedDefault))
}

namespace config {

static Config g_cfg;
static std::recursive_mutex g_mx;

Config& Get() { return g_cfg; }
std::recursive_mutex& Mutex() { return g_mx; }

static fs::path PathOf() { return util::AppDir() / L"settings.json"; }

std::vector<FilterPreset> DefaultFilters() {
    auto P = [](const char* n, float exp, float br, float con, float gam, float sat, float temp) {
        FilterPreset f; f.name = n; f.exposure = exp; f.brightness = br; f.contrast = con;
        f.gamma = gam; f.saturation = sat; f.temperature = temp; f.builtin = true; return f;
    };
    return {
        P("Off",           1.00f, 0.00f, 1.00f, 1.00f, 1.00f,  0.00f),
        P("Night Vision",  1.25f, 0.02f, 1.10f, 2.00f, 0.92f,  0.00f),  // see in pitch-black games
        P("Midnight",      1.15f, 0.02f, 1.05f, 1.60f, 1.00f, -0.15f),  // gentler shadow lift
        P("Vivid",         1.00f, 0.00f, 1.12f, 1.05f, 1.45f,  0.00f),
        P("Cinematic",     0.95f, 0.00f, 1.18f, 0.95f, 0.80f,  0.25f),
        P("Crisp",         1.05f, 0.00f, 1.25f, 1.10f, 1.15f, -0.10f),
        P("Noir",          1.00f, 0.00f, 1.20f, 1.05f, 0.00f,  0.00f),
    };
}

void Load() {
    std::string s;
    if (util::ReadFileBytes(PathOf(), s)) {
        try {
            g_cfg = json::parse(s).get<Config>();
        } catch (const std::exception& e) {
            util::Log("settings.json parse failed: %s (using defaults)", e.what());
        }
    }
    if (g_cfg.filters.empty()) g_cfg.filters = DefaultFilters();
    if (g_cfg.activeFilter < 0 || g_cfg.activeFilter >= (int)g_cfg.filters.size()) g_cfg.activeFilter = 0;
}

// One save at a time: they all go through the same temporary file, so two at once (the in-game
// timer slider and the settings window, say) could leave a half-written settings file.
static std::mutex g_saveMx;

void Save() {
    std::lock_guard saving(g_saveMx);
    std::string s;
    {
        std::lock_guard lk(g_mx);
        s = json(g_cfg).dump(2);
    }
    util::WriteFileBytes(PathOf(), s);
}

} // namespace config
