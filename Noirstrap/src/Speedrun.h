#pragma once
#include <string>

// Speedrun timer: a click-through, always-on-top panel in the top-left corner of the Roblox window
// (nothing is injected into the game). The clock is QueryPerformanceCounter, shown to the
// millisecond. One key (registered only while Roblox / Noirstrap is in front) starts, pauses and
// resets it in turn; another shows / hides it.
struct SpeedrunCfg;

namespace speedrun {

void Start();
void Stop();

void ToggleShown();         // hotkey: show / hide
bool Shown();
void StartPause();          // hotkey: start, pause, resume (also shows it)
void Reset();               // back to 0:00.000, stopped
void Cycle();               // the one hotkey: start -> pause -> reset -> start ... (starting shows it)

bool Running();
double Seconds();           // elapsed run time
std::string Format(double sec, bool ms = true);   // "1:02.345", "1:02:03.456"
int VisibleHeight();        // px the panel takes in the top-left corner right now (0 when hidden)

void TestShot(const wchar_t* pngPath, double sec, bool running, int runKey, int mode = 0);   // --speedrun-shot (mode 1: 40 min countdown)

bool Done();                // countdown hit 0 (until reset)
// The time as shown: stopwatch "1:02" + ".345", countdown "39:58" (rounded up) + "".
void Display(const SpeedrunCfg& c, double elapsed, std::string& big, std::string& tail);

const char* ShowKeyName(int idx);    // 0 Alt+T, 1 Alt+Y, 2 Ctrl+Shift+T
const char* RunKeyName(int idx);     // 0 F1, 1 F4, 2 F5, 3 Home, 4 Alt+S

}
