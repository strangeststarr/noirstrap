#pragma once
#include "Config.h"
#include <atomic>

// Screen filters for Roblox, no injection:
//  - gamma / exposure / brightness / contrast / temperature -> the display gamma ramp of the
//    monitor Roblox is on (per-monitor, exact curves)
//  - saturation -> Windows Magnification fullscreen color matrix (all monitors)
// Applied only while a Roblox window (or the Noirstrap filter panel) is in front.
namespace filters {

void Start();
void Stop();

// Keep the filter applied even if Roblox isn't the foreground window (panel open / live preview).
void SetForce(bool on);
// Apply the active preset right now regardless of focus or the enabled switch (hold-to-test).
void SetPreview(bool on);

// Transform one colour (0..1) the way the filter would; used for UI previews.
void Preview(const FilterPreset& f, float rgb[3]);

// 1.0 = full strength applied, < 1 = Windows' gamma range limit scaled it down.
float AppliedStrength();
bool Active();

// Raises Windows' gamma range limit (HKLM, asks for admin). Takes effect after sign-out.
bool UnlockGammaRange();
bool GammaRangeUnlocked();

}
