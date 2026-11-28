#include "Theme.h"
#include <array>
#include <mutex>
#include <vector>
#include <cmath>
#include <algorithm>

namespace theme {

static const Preset kPresets[] = {
    { "noir",     "Noir",     "Ultra black. Pure black and white.", { 0x000000, 0x808080, 0xFFFFFF, 2.1f } },
    { "classic",  "Old Noir", "The original greys.",                { 0x000000, 0x808080, 0xFFFFFF, 1.0f } },
    { "paper",    "Paper",    "Light mode.",                        { 0xF4F3EF, 0x77756F, 0x101012, 1.0f } },
    { "midnight", "Midnight", "Deep navy, cool blue.",              { 0x03060F, 0x5873C4, 0xE8EEFF, 1.0f } },
    { "crimson",  "Crimson",  "Blood red on black.",                { 0x0E0304, 0xC23A48, 0xFFE8EA, 1.0f } },
    { "ember",    "Ember",    "Warm orange glow.",                  { 0x0D0503, 0xC0612F, 0xFFEEE2, 1.0f } },
    { "gold",     "Gold",     "Old film, warm gold.",               { 0x0C0905, 0xB48C4E, 0xFFF6E2, 1.0f } },
    { "forest",   "Forest",   "Dark green, soft mint.",             { 0x030C07, 0x4FA06C, 0xE6FFEE, 1.0f } },
    { "ocean",    "Ocean",    "Teal and ice.",                      { 0x020C0E, 0x3AA8B4, 0xE2FDFF, 1.0f } },
    { "amethyst", "Amethyst", "Violet night.",                      { 0x09050F, 0x8C64D2, 0xF3ECFF, 1.0f } },
    { "sakura",   "Sakura",   "Cherry blossom pink.",               { 0x10060B, 0xD27399, 0xFFECF3, 1.0f } },
};

const Preset* Presets(int& count) { count = (int)(sizeof kPresets / sizeof kPresets[0]); return kPresets; }

uint32_t ParseHex(const std::string& s, uint32_t fallback) {
    std::string h;
    for (char ch : s) if (ch != '#' && ch != ' ') h += ch;
    if (h.size() != 6) return fallback;
    uint32_t v = 0;
    for (char ch : h) {
        int d = (ch >= '0' && ch <= '9') ? ch - '0' : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10 : (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
        if (d < 0) return fallback;
        v = v * 16 + d;
    }
    return v;
}

std::string Hex(uint32_t rgb) { char b[8]; snprintf(b, sizeof b, "#%06X", rgb & 0xFFFFFF); return b; }
ImU32 Rgb(uint32_t rgb, int alpha) { return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, alpha); }

Colors Resolve(const ThemeCfg& cfg, bool* identity, std::string* name) {
    if (identity) *identity = false;
    for (auto& p : kPresets) if (cfg.active == p.id) {
        if (identity) *identity = cfg.active == "classic";   // drawn exactly as the code draws it
        if (name) *name = p.name;
        return p.c;
    }
    for (auto& t : cfg.custom) if (cfg.active == t.id) {
        Colors c;
        c.bg = ParseHex(t.bg, 0x000000); c.mid = ParseHex(t.mid, 0x808080); c.fg = ParseHex(t.fg, 0xFFFFFF);
        c.contrast = std::clamp(t.contrast, 0.6f, 2.f);
        if (name) *name = t.name;
        return c;
    }
    if (identity) *identity = false;   // unknown id (or the retired "mono"): Noir
    if (name) *name = "Noir";
    return kPresets[0].c;
}

// grey (0..255) -> 0xRRGGBB in theme c
static uint32_t Ramp(const Colors& c, int grey) {
    float v = grey / 255.f, k = c.contrast;
    if (k != 1.f) v = v < 0.5f ? 0.5f * std::pow(2.f * v, k) : 1.f - 0.5f * std::pow(2.f * (1.f - v), k);
    uint32_t a = c.bg, b = c.mid; float t = v * 2.f;
    if (v >= 0.5f) { a = c.mid; b = c.fg; t = v * 2.f - 1.f; }
    auto ch = [&](int sh) { float x = ((a >> sh) & 255) + (((int)((b >> sh) & 255) - (int)((a >> sh) & 255)) * t); return (uint32_t)std::clamp((int)std::lround(x), 0, 255); };
    return (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

static std::mutex g_mx;
static bool g_identity = true, g_light = false;
static Colors g_cur;
static std::array<ImU32, 256> g_lut{};   // grey -> ImU32 rgb (alpha 0)

void Apply(const ThemeCfg& cfg) {
    bool id = true;
    Colors c = Resolve(cfg, &id);
    std::array<ImU32, 256> lut{};
    for (int i = 0; i < 256; ++i) { uint32_t rgb = Ramp(c, i); lut[i] = Rgb(rgb, 0); }
    uint32_t bg = Ramp(c, 12);
    float lum = 0.299f * ((bg >> 16) & 255) + 0.587f * ((bg >> 8) & 255) + 0.114f * (bg & 255);
    std::lock_guard lk(g_mx);
    g_identity = id; g_cur = c; g_lut = lut; g_light = lum > 140;
}

bool IsLight() { std::lock_guard lk(g_mx); return g_light; }

// A vertex colour counts as grey when its channels are within this of each other. Anything more
// colourful (the green "unlocked" bar, swatches) keeps its colour.
static inline bool Greyish(ImU32 col, int& grey) {
    int r = (col >> IM_COL32_R_SHIFT) & 255, g = (col >> IM_COL32_G_SHIFT) & 255, b = (col >> IM_COL32_B_SHIFT) & 255;
    int mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
    if (mx - mn > 24) return false;
    grey = (r + g + b) / 3;
    return true;
}

ImU32 MapWith(const Colors& c, ImU32 col) {
    int grey;
    if (!Greyish(col, grey)) return col;
    return Rgb(Ramp(c, grey), (col >> IM_COL32_A_SHIFT) & 255);
}

struct Range { const ImDrawList* list; int a, b; };
static thread_local std::vector<Range> t_ranges;
static thread_local std::vector<int> t_open;   // indices into t_ranges still open

void NoMapBegin(ImDrawList* dl) { t_ranges.push_back({ dl, dl->VtxBuffer.Size, -1 }); t_open.push_back((int)t_ranges.size() - 1); }
void NoMapEnd(ImDrawList* dl) {
    for (int i = (int)t_open.size() - 1; i >= 0; --i) {
        Range& r = t_ranges[t_open[i]];
        if (r.list == dl) { r.b = dl->VtxBuffer.Size; t_open.erase(t_open.begin() + i); return; }
    }
}

void Remap(ImDrawData* dd) {
    std::vector<Range> ranges;
    ranges.swap(t_ranges);
    t_open.clear();
    std::array<ImU32, 256> lut;
    { std::lock_guard lk(g_mx); if (g_identity) return; lut = g_lut; }
    if (!dd) return;
    static thread_local std::vector<uint8_t> skip;
    for (ImDrawList* l : dd->CmdLists) {
        const int nv = l->VtxBuffer.Size;
        skip.assign(nv, 0);
        for (const ImDrawCmd& cmd : l->CmdBuffer) {
            if (cmd.UserCallback || cmd.TexRef._TexData != nullptr) continue;   // atlas (text + shapes): themed
            for (unsigned i = 0; i < cmd.ElemCount; ++i) {                      // a picture: leave it alone
                unsigned v = cmd.VtxOffset + l->IdxBuffer[cmd.IdxOffset + i];
                if (v < (unsigned)nv) skip[v] = 1;
            }
        }
        for (const Range& r : ranges) if (r.list == l) {
            int b = r.b < 0 ? nv : std::min(r.b, nv);
            for (int i = std::max(0, r.a); i < b; ++i) skip[i] = 1;
        }
        ImDrawVert* vx = l->VtxBuffer.Data;
        for (int i = 0; i < nv; ++i) {
            if (skip[i]) continue;
            ImU32 c = vx[i].col;
            int grey;
            if (!Greyish(c, grey)) continue;
            vx[i].col = lut[grey] | (c & IM_COL32_A_MASK);
        }
    }
}

void ClearColor(float out[4]) {
    ImU32 c;
    { std::lock_guard lk(g_mx); c = g_identity ? IM_COL32(8, 8, 8, 255) : (g_lut[8] | IM_COL32_A_MASK); }
    out[0] = ((c >> IM_COL32_R_SHIFT) & 255) / 255.f; out[1] = ((c >> IM_COL32_G_SHIFT) & 255) / 255.f;
    out[2] = ((c >> IM_COL32_B_SHIFT) & 255) / 255.f; out[3] = 1.f;
}

}
