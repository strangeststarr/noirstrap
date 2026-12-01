#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <map>
#include <cstdint>

// A screen filter: applied to the monitor Roblox is on while Roblox is in front.
struct FilterPreset {
    std::string name = "New filter";
    float exposure    = 1.0f;   // multiplier, 0.5 .. 3
    float brightness  = 0.0f;   // offset, -0.3 .. 0.3
    float contrast    = 1.0f;   // 0.5 .. 2
    float gamma       = 1.0f;   // 0.5 .. 3   (>1 lifts shadows)
    float saturation  = 1.0f;   // 0 .. 2
    float temperature = 0.0f;   // -1 cool .. +1 warm
    bool  builtin     = false;
};

// Who the app greets and in what language. Set by the first-run setup, editable in Settings.
struct Profile {
    bool setupDone = false;     // false: run the welcome setup before anything else
    std::string nickname;
    int lang = 0;               // 0 English, 1 Spanish
    bool musicMini = false;     // music panel was last used minimized: Alt+M reopens it that way
    bool noticeSeen = false;    // developer notice (antivirus) shown once
    std::string lastVersion;    // newest version whose "What's new" was shown (empty: from before 2.0)
};

// Settings that only apply while a specific game is being played (keyed by universe id).
struct GameProfile {
    std::string name;                // display only
    bool enabled = true;
    std::string filter;              // "" = keep your global filter, otherwise a preset name ("Off" turns it off)
    int crosshair = -1;              // -1 keep, 0 off, 1 on
    int overlay = -1;                // -1 keep, 0 hide, 1 show
    int fpsCap = -1;                 // -1 keep, 0 uncapped, else cap (used when you launch straight into this game)
};

struct CrosshairCfg {
    bool enabled = false;
    int  style = 0;                  // 0 cross, 1 dot, 2 circle, 3 T, 4 chevron, 5 cross + circle
    uint32_t color = 0xFFFFFFFF;     // ARGB
    float size = 9, thickness = 2, gap = 4;
    bool outline = true;
    bool centerDot = false;
    int opacity = 100;
    int key = 0;                     // 0 Alt+H, 1 Alt+K, 2 Ctrl+Shift+H
};

struct ReplayCfg {
    bool enabled = false;            // opt-in: records the Roblox window into a rolling buffer
    int seconds = 30;                // 15 / 30 / 60 / 120
    int quality = 1;                 // 0 720p, 1 1080p, 2 window size
    int fps = 60;                    // 30 / 60
    int audio = 1;                   // 0 none, 1 Roblox only, 2 everything you hear
    int key = 0;                     // 0 Alt+C, 1 Alt+R, 2 Ctrl+Shift+R
    std::string folder;              // "" = Videos/Noirstrap
    bool showCard = true;
};

// Anti-AFK (opt-in): presses keys in the Roblox window you started it in, only while that window is in front.
struct AfkCfg {
    bool enabled = false;            // the feature (Settings); the in-game panel starts/stops it
    int mode = 0;                    // 0 circle (hold Left + Up), 1 W then S
    float holdSec = 0.6f;            // W+S: how long each key is held
    float intervalSec = 8.f;         // W+S: pause between presses
    int key = 0;                     // panel: 0 Alt+A, 1 Alt+Q, 2 Ctrl+Shift+A
    bool background = false;         // keep it going while you use other windows (short focus nudges)
    float nudgeMin = 5.f;            // minutes between nudges
    bool others = false;             // also keep the other Roblox clients awake (quick taps, focus comes back)
    float othersMin = 2.f;           // minutes between taps on the other clients
    float tapSec = 0.15f;            // how long W / S are held on the other clients
    std::map<std::string, float> holds;   // per window ("1", "2"... as in Roblox #1, #2): W / S hold time
};

// Speedrun timer (Overlay page): a panel in the top-left of the Roblox window.
struct SpeedrunCfg {
    bool enabled = false;            // the feature: registers its hotkeys; the show key brings the panel up
    int key = 0;                     // show / hide: 0 Alt+T, 1 Alt+Y, 2 Ctrl+Shift+T
    int runKey = 0;                  // one key: start -> pause -> reset. 0 F1, 1 F4, 2 F5, 3 Home, 4 Alt+S
    float scale = 1.f;
    int opacity = 85;
    bool hints = true;               // key reminder under the time while it isn't running
    int mode = 0;                    // 0 stopwatch (speedrun), 1 countdown
    int minutes = 40;                // countdown length
    bool popUp = true;               // countdown: a hidden timer shows itself when it hits 0
    bool sound = true;               // countdown: a chime when it hits 0
};

struct ModsCfg {
    std::string cursor;              // "" = Roblox default, "b:<id>" built-in, "u:<file>" your own
    std::string font;                // same scheme
    bool userCursorCentered = false; // your own cursors: click point in the middle (dots, rings) instead of top-left
};

// App themes. The UI is drawn in greys; a theme maps every grey onto three colours (dark end, mid
// tones, light end) when the frame is drawn, so the whole app follows. Colours are "#RRGGBB".
struct CustomTheme {
    std::string id, name;
    std::string bg = "#000000", mid = "#808080", fg = "#FFFFFF";
    float contrast = 1.f;            // 0.6 soft ... 2 stark
};
// Animation sets (Themes page). set = a preset id, or "custom" to use the fields as they are.
struct MotionCfg {
    std::string set = "cinematic";
    int intro = 0, enter = 0, backdrop = 0;
    float speed = 1.f;
};
struct ThemeCfg {
    std::string active = "noir";     // a preset id, or a custom theme's id
    std::vector<CustomTheme> custom;
};

struct GamesCfg {
    bool serverCard = true;          // card with the game + server region when you join
    bool autoReconnect = false;      // rejoin after "lost connection"
    bool sameServer = true;          // try the same server first
    bool history = true;
    std::map<std::string, GameProfile> profiles;
    std::map<std::string, std::string> labels;   // instance number -> your label ("1" -> "Main")
    bool ecoBackground = false;      // background clients get Windows' efficiency mode
    bool crashCard = true;           // "Roblox crashed - rejoin" card
    bool discordJoin = false;        // Discord presence gets a "Join server" button (opt-in)
    bool rejoinKey = true;           // Alt+R rejoins the server you were on
};

struct Config {
    Profile profile;
    CrosshairCfg crosshair;
    AfkCfg afk;
    ReplayCfg replay;
    ModsCfg mods;
    GamesCfg games;
    ThemeCfg theme;
    MotionCfg motion;
    SpeedrunCfg speedrun;
    // ---- Startup
    bool showStartMenu = true;
    bool hideOnLaunch  = false;   // settings window tucks into the tray once Roblox opens from it

    // ---- Multi-instance / launching
    bool multiInstance      = true;
    bool renameWindows      = true;   // "Roblox #1", "Roblox #2"...
    bool backgroundThrottle = true;   // unfocused instances: lower priority + trim RAM
    bool exitWhenIdle       = true;   // protocol launches: quit once all Roblox windows closed
    bool autoUpdate         = true;   // check for new Roblox releases in the background
    bool selfUpdate         = true;   // keep Noirstrap itself up to date from its GitHub releases

    // ---- FPS
    bool fpsUnlock = true;
    int  fpsCap    = 240;             // 0 = uncapped

    // ---- Graphics (allowlisted Fast Flags)
    int  renderer        = 0;         // 0 auto, 1 D3D11, 2 Vulkan, 3 OpenGL
    bool qualityOverride = false;
    int  qualityLevel    = 1;         // 1..21 (FRM quality)
    int  textureQuality  = -1;        // -1 default, 0..3
    int  msaa            = -1;        // -1 default, 0,1,2,4,8
    bool lowMeshLod      = false;     // force lowest CSG/mesh LOD
    bool noGrass         = false;
    bool graySky         = false;
    bool pauseVoxelizer  = false;     // freezes voxel lighting updates (less CPU)
    bool disableDpiScale = false;
    bool exclusiveFullscreen = false; // Alt+Enter = real exclusive fullscreen

    // ---- File-level tweaks
    bool stripTextures   = false;     // removes material textures (flat/smooth look)
    bool forceLowGraphicsSetting = false; // writes in-game Graphics Quality = 1

    // ---- Process
    int  priority   = 0;              // 0 normal, 1 above normal, 2 high
    bool highPerfGpu = true;          // Windows GPU preference: high performance

    // ---- Overlay
    bool overlay           = false;   // opt-in
    bool overlayOnlyRoblox = true;
    int  overlayKey        = 0x77;    // VK_F8
    int  overlayCorner     = 0;       // 0 TL, 1 TR, 2 BL, 3 BR
    int  overlayOpacity    = 82;      // %
    float overlayScale     = 1.0f;
    bool ovCpu = true, ovGpu = true, ovRam = true, ovVram = true, ovTemps = true, ovRoblox = true, ovGraph = true, ovClock = false;
    bool  overlayLocked = false;      // true = click-through, can't be dragged
    float overlayFx = -1, overlayFy = -1;   // dragged spot, as a fraction of the free space (-1 = use the corner)

    // ---- Music panel (experimental)
    bool  music    = false;           // opt-in
    bool  musicLink = false;          // browser extension link (YouTube Music queue + playlists), opt-in
    int   musicKey = 0;               // 0 Alt+M, 1 Alt+N, 2 Ctrl+Shift+M
    float musicFx = -1, musicFy = -1; // dragged spot over the Roblox window (-1 = default)
    float filterFx = -1, filterFy = -1;
    float miniFx = -1, miniFy = -1;   // minimized player spot (-1 = top right)

    // ---- Filters
    bool filtersEnabled   = false;
    bool filterOnlyRoblox = true;
    int  filterKey        = 0;        // 0 Alt+X, 1 Alt+G, 2 Ctrl+Shift+F
    int  activeFilter     = 1;
    std::vector<FilterPreset> filters;

    // ---- Discord Rich Presence
    bool discordPresence = false;     // opt-in
    bool discordShowGame = true;      // only used when presence is on

    // ---- Advanced
    std::string customFlags = "{\n}";

    // ---- Protocol backup (whatever launcher was registered before us)
    std::string prevPlayerCmd;
    std::string prevRobloxCmd;
    bool askedDefault = false;
};

namespace config {
Config& Get();
std::recursive_mutex& Mutex();
void Load();
void Save();
std::vector<FilterPreset> DefaultFilters();
}
