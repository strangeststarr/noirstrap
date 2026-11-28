#pragma once
#include <cstdint>
#include <string>
#include "imgui.h"
#include "Config.h"

// App themes. Everything in the UI is drawn in greys (plus pictures). Right before a frame goes to
// the GPU, Remap() runs every grey vertex through a 256-entry table built from three colours:
// grey 0 -> bg, grey 128 -> mid, grey 255 -> fg, with an optional contrast curve. "classic" (Old Noir)
// is the untouched original; "noir" is the default, ultra black. So one table
// recolours every page, panel and animation without touching the drawing code. Pictures (game
// icons, album art), coloured marks and ranges wrapped in NoMapBegin/End (theme previews, the
// colour picker) are left as they are.
namespace theme {

struct Colors { uint32_t bg = 0x000000, mid = 0x808080, fg = 0xFFFFFF; float contrast = 1.f; };   // 0xRRGGBB
struct Preset { const char* id; const char* name; const char* desc; Colors c; };

const Preset* Presets(int& count);
Colors Resolve(const ThemeCfg& cfg, bool* identity = nullptr, std::string* name = nullptr);
void Apply(const ThemeCfg& cfg);        // rebuilds the table; call after any change
bool IsLight();                         // the current theme's background is light

ImU32 MapWith(const Colors& c, ImU32 col);   // previews: what a grey looks like in theme c (alpha kept)
void Remap(ImDrawData* dd);                  // call between ImGui::Render() and the backend's RenderDrawData
void ClearColor(float out[4]);               // the window's clear colour in the current theme

void NoMapBegin(ImDrawList* dl);   // vertices added between these two keep their real colours
void NoMapEnd(ImDrawList* dl);

uint32_t ParseHex(const std::string& s, uint32_t fallback);   // "#RRGGBB" / "RRGGBB"
std::string Hex(uint32_t rgb);                                // "#RRGGBB"
ImU32 Rgb(uint32_t rgb, int alpha = 255);                     // 0xRRGGBB -> ImU32

}
