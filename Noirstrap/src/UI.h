#pragma once
#include <imgui.h>
#include <string>

struct MotionCfg;   // Config.h

namespace ui {

struct Fonts { ImFont* body; ImFont* semi; ImFont* title; ImFont* brand; ImFont* tiny; ImFont* hero; };

void Init(const Fonts& f);
void ApplyTheme(float scale);

void Draw();                 // full app
void DrawStart();            // start menu: launch or settings
void DrawSplash();           // compact "launching" card for browser launches
void DrawPanel();            // in-game filter panel (Alt+X)
void DrawMusic();            // in-game music panel (Alt+M, experimental)
void DrawAfk();              // in-game anti-AFK panel (Alt+A, when turned on in Settings)
void DrawSetup();            // first-run welcome: language + nickname
void DrawWhatsNew();         // release notes, once after every update (and from Settings / start menu)
void SetWhatsNewFromApp(bool v);   // opened from the app: the button says "Back"
bool OverStartLink(float x, float y);   // start menu: the "What's new" link sits in the drag area

// Updater screen (a newer Noirstrap.exe run over an older install)
struct UpdateView {
    std::string from, to;              // versions ("" from = before 1.9)
    bool sameVersion = false;
    int step = 0;                      // 0 closing the old version, 1 installing, 2 starting, 3 done
    bool waiting = false;              // step 0 is waiting for Roblox to close
    bool failed = false;
    std::string err;
    bool hideRequested = false, forceRequested = false, closeRequested = false;   // set by the buttons
};
void DrawUpdate(UpdateView& v);
void ApplyMotion(const MotionCfg& m);   // animation set (Themes page)
void StartIntro();           // launch animation, drawn over whatever screen comes first
void DrawIntro();            // call after the screen is drawn, before Render
bool IntroActive();
void TestSetPage(int p);     // test hooks
void TestSetScroll(float y);
void TestOpenPalette(const std::string& query);
void TestSetSetupStep(int s);   // also: 2 = show only the developer notice (existing installs)
void PreFrame();             // between frames: loads fonts the Mods page wants to preview

// Minimized music player (drawn in its own window/context by MiniPlayer.cpp)
struct MiniLayout {
    ImVec2 card, cardSize;         // window-local
    ImVec2 drawer, drawerSize;
    float drawerT = 0;             // 0 closed .. 1 open
    bool drawerLeft = true, drawerUp = false;
    bool justOpened = false;
};
void DrawMini(const MiniLayout& L);
Fonts SwapFonts(const Fonts& f);   // the mini player has its own font atlas; returns the old set

void LaunchReady();          // start menu launch scene: Roblox's window is up (plays the finish)
void SetCover(float a);      // window-mode transition cover, 0..1 (drawn by DrawCover, last thing each frame)
void DrawCover();
bool PaletteOpen();          // Ctrl+K search is up (keyboard nav off: it handles the arrows itself)
void ResetAnim();            // replay the intro animation of whatever is drawn next
void Toast(const std::string& s);
bool ConsumeSaveRequest();   // true once after a setting changed (debounced save)

}
