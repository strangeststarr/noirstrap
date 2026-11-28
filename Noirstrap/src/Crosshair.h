#pragma once
#include "Config.h"
#include <vector>

// Crosshair drawn over the centre of the Roblox window: a click-through, always-on-top
// window (nothing is injected into the game).
namespace crosshair {

void Start();
void Stop();
void Toggle();              // hotkey: show / hide for this session
bool Shown();

// Shape in pixels around the centre (0,0); the settings preview draws the same thing.
struct Prim { enum Kind { Line, Ring, Dot } kind; float x1, y1, x2, y2, r; };
std::vector<Prim> Shape(const CrosshairCfg& c);
const char* StyleName(int style);
constexpr int kStyles = 6;
const char* KeyName(int idx);

}
