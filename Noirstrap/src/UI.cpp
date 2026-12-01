#include "UI.h"
#include "App.h"
#include "Config.h"
#include "Launcher.h"
#include "Installer.h"
#include "SysMonitor.h"
#include "Overlay.h"
#include "Protocol.h"
#include "Tweaks.h"
#include "Filters.h"
#include "ClipEdit.h"
#include "Discord.h"
#include "Media.h"
#include "BrowserLink.h"
#include "MiniPlayer.h"
#include "Hotkeys.h"
#include "Speedrun.h"
#include "SelfUpdate.h"
#include "MultiInstance.h"
#include "Util.h"
#include "Setup.h"
#include "Lang.h"
#include "Games.h"
#include "Crosshair.h"
#include "Replay.h"
#include "Mods.h"
#include "AntiAfk.h"
#include "Backup.h"
#include "Theme.h"
#include "Card.h"
#include "Http.h"
#include <functional>
#include <mutex>
#include <shellapi.h>
#include <shobjidl.h>
#include <set>
#include <ctime>
#include <imgui_internal.h>
#include <imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <vector>
#include <thread>
#include <map>
#include <d3d11.h>

namespace ui {

// ------------------------------------------------------------------ palette
static const ImU32 C_CARD    = IM_COL32(18, 18, 19, 215);
static const ImU32 C_LINE    = IM_COL32(255, 255, 255, 20);
static const ImU32 C_TEXT    = IM_COL32(244, 244, 244, 255);
static const ImU32 C_DIM     = IM_COL32(150, 150, 150, 255);
static const ImU32 C_FAINT   = IM_COL32(85, 85, 85, 255);
static const ImU32 C_WHITE   = IM_COL32(255, 255, 255, 255);
static const ImU32 C_BLACK   = IM_COL32(0, 0, 0, 255);

static Fonts F;
static float S = 1.f;
static int g_page = 0;
static float g_testScroll = -1;
static double g_pageT0 = -10;     // page switch time (fade/slide)
static double g_animT0 = 0;       // intro animation start (start menu, splash, panel)
static int g_cardIdx = 0;         // stagger index within the current page
static bool g_dirty = false;
static double g_dirtyAt = 0;
static std::string g_toast;
static double g_toastAt = -10;
static float g_pageAlpha = 1.f;

static void Dirty() { g_dirty = true; g_dirtyAt = ImGui::GetTime(); }
void Toast(const std::string& s) { g_toast = lang::T(s); g_toastAt = ImGui::GetTime(); }
void ResetAnim() { g_animT0 = ImGui::GetTime(); g_pageT0 = ImGui::GetTime(); }

bool ConsumeSaveRequest() {
    if (g_dirty && ImGui::GetTime() - g_dirtyAt > 0.4) { g_dirty = false; return true; }
    return false;
}

void Init(const Fonts& f) { F = f; }
Fonts SwapFonts(const Fonts& f) { Fonts old = F; F = f; return old; }

// ------------------------------------------------------------------ easing / anim helpers
static float Clamp01(float x) { return std::clamp(x, 0.f, 1.f); }
static float EaseOut(float t) { t = Clamp01(t); return 1.f - (1.f - t) * (1.f - t) * (1.f - t); }
static float EaseOutBack(float t) { t = Clamp01(t); const float c1 = 1.70158f, c3 = c1 + 1; return 1 + c3 * std::pow(t - 1, 3.f) + c1 * std::pow(t - 1, 2.f); }
static float Since(double t0) { return (float)(ImGui::GetTime() - t0); }

// Smoothly approaches `target` per widget id.
static float Approach(ImGuiID id, float target, float speed = 14.f) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    float v = st->GetFloat(id, target);
    v += (target - v) * std::min(1.f, ImGui::GetIO().DeltaTime * speed);
    st->SetFloat(id, v);
    return v;
}

static ImU32 A(ImU32 c, float mul = 1.f) { return ImGui::GetColorU32(c, mul); }   // applies style alpha
static ImU32 Mix(ImU32 a, ImU32 b, float t) {
    ImVec4 x = ImGui::ColorConvertU32ToFloat4(a), y = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImLerp(x, y, Clamp01(t)));
}

// ------------------------------------------------------------------ backdrop
// Smooth radial light: one triangle fan with a mid ring so the falloff isn't linear (no banding rings).
static void RadialGlow(ImDrawList* dl, ImVec2 c, float r, int alpha) {
    const int seg = 72;
    ImVec2 uv = dl->_Data->TexUvWhitePixel;
    dl->PrimReserve(seg * 9, 1 + seg * 2);
    unsigned base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(c, uv, IM_COL32(255, 255, 255, alpha));
    for (int i = 0; i < seg; ++i) {
        float an = i * 6.2831853f / seg;
        dl->PrimWriteVtx(ImVec2(c.x + std::cos(an) * r * 0.45f, c.y + std::sin(an) * r * 0.45f), uv, IM_COL32(255, 255, 255, alpha * 45 / 100));
    }
    for (int i = 0; i < seg; ++i) {
        float an = i * 6.2831853f / seg;
        dl->PrimWriteVtx(ImVec2(c.x + std::cos(an) * r, c.y + std::sin(an) * r), uv, IM_COL32(255, 255, 255, 0));
    }
    for (int i = 0; i < seg; ++i) {
        unsigned m0 = base + 1 + i, m1 = base + 1 + (i + 1) % seg, o0 = m0 + seg, o1 = m1 + seg;
        dl->PrimWriteIdx((ImDrawIdx)base); dl->PrimWriteIdx((ImDrawIdx)m0); dl->PrimWriteIdx((ImDrawIdx)m1);
        dl->PrimWriteIdx((ImDrawIdx)m0); dl->PrimWriteIdx((ImDrawIdx)o0); dl->PrimWriteIdx((ImDrawIdx)o1);
        dl->PrimWriteIdx((ImDrawIdx)m0); dl->PrimWriteIdx((ImDrawIdx)o1); dl->PrimWriteIdx((ImDrawIdx)m1);
    }
}

#include "UIMotion.inl"   // animation sets: intro, entrances, backgrounds, speed

void ApplyTheme(float scale) {
    S = scale;
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowRounding = 0; st.ChildRounding = 14; st.FrameRounding = 9; st.PopupRounding = 10;
    st.GrabRounding = 9; st.ScrollbarRounding = 8; st.TabRounding = 6;
    st.WindowBorderSize = 0; st.ChildBorderSize = 1; st.FrameBorderSize = 0; st.PopupBorderSize = 1;
    st.WindowPadding = ImVec2(0, 0); st.FramePadding = ImVec2(12, 9); st.ItemSpacing = ImVec2(10, 10);
    st.ScrollbarSize = 9; st.GrabMinSize = 18;
    ImVec4* c = st.Colors;
    auto V = [](int r, int g, int b, int a = 255) { return ImVec4(r / 255.f, g / 255.f, b / 255.f, a / 255.f); };
    c[ImGuiCol_Text] = V(244, 244, 244);           c[ImGuiCol_TextDisabled] = V(110, 110, 110);
    c[ImGuiCol_WindowBg] = V(8, 8, 8);             c[ImGuiCol_ChildBg] = V(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = V(20, 20, 21, 250);      c[ImGuiCol_Border] = V(255, 255, 255, 20);
    c[ImGuiCol_FrameBg] = V(255, 255, 255, 14);    c[ImGuiCol_FrameBgHovered] = V(255, 255, 255, 24);
    c[ImGuiCol_FrameBgActive] = V(255, 255, 255, 32);
    c[ImGuiCol_Button] = V(255, 255, 255, 16);     c[ImGuiCol_ButtonHovered] = V(255, 255, 255, 30);
    c[ImGuiCol_ButtonActive] = V(255, 255, 255, 44);
    c[ImGuiCol_Header] = V(255, 255, 255, 16);     c[ImGuiCol_HeaderHovered] = V(255, 255, 255, 28);
    c[ImGuiCol_HeaderActive] = V(255, 255, 255, 40);
    c[ImGuiCol_SliderGrab] = V(240, 240, 240);     c[ImGuiCol_SliderGrabActive] = V(255, 255, 255);
    c[ImGuiCol_CheckMark] = V(255, 255, 255);
    c[ImGuiCol_ScrollbarBg] = V(0, 0, 0, 0);       c[ImGuiCol_ScrollbarGrab] = V(255, 255, 255, 30);
    c[ImGuiCol_ScrollbarGrabHovered] = V(255, 255, 255, 50); c[ImGuiCol_ScrollbarGrabActive] = V(255, 255, 255, 70);
    c[ImGuiCol_Separator] = V(255, 255, 255, 20);
    c[ImGuiCol_TableHeaderBg] = V(0, 0, 0, 0);     c[ImGuiCol_TableBorderLight] = V(255, 255, 255, 16);
    c[ImGuiCol_TableBorderStrong] = V(255, 255, 255, 20); c[ImGuiCol_TableRowBgAlt] = V(255, 255, 255, 6);
    c[ImGuiCol_TextSelectedBg] = V(255, 255, 255, 60);
    c[ImGuiCol_NavCursor] = V(255, 255, 255, 120);
    st.ScaleAllSizes(scale);
    st.FontScaleDpi = scale;
}

// ------------------------------------------------------------------ text helpers
// Every helper below translates its text (lang::T: English in, Spanish out when Spanish is on).
// User content (song titles, game names...) goes through the *Raw variants instead.
using lang::T;

static void Text(ImFont* f, ImU32 col, const char* fmt, ...) {
    char buf[1024]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, T(fmt), ap); va_end(ap);
    std::string out = strcmp(fmt, "%s") == 0 ? T(std::string(buf)) : std::string(buf);   // Text("%s", "Literal")
    ImGui::PushFont(f, f->LegacySize);
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    ImGui::TextUnformatted(out.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

static void Wrapped(ImU32 col, const char* s, float wrapX = 0) {
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    ImGui::PushTextWrapPos(wrapX);
    ImGui::TextUnformatted(T(s));
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

static void TextAtRaw(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, const char* s) {
    dl->AddText(f, size * S, p, A(col), s);
}

static void TextAt(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, const char* s) {
    dl->AddText(f, size * S, p, A(col), T(s));
}

static ImVec2 MeasureRaw(ImFont* f, float size, const char* s) { return f->CalcTextSizeA(size * S, FLT_MAX, 0, s); }
static ImVec2 Measure(ImFont* f, float size, const char* s) { return MeasureRaw(f, size, T(s)); }
static std::string Fmt1(const char* en, const std::string& a) {   // translated sentence with one "%s" slot
    std::string f = T(en);
    auto p = f.find("%s");
    if (p != std::string::npos) f.replace(p, 2, a);
    return f;
}
static std::string Ellipsize(ImFont* f, float size, const std::string& s, float maxW) {
    if (MeasureRaw(f, size, s.c_str()).x <= maxW) return s;
    std::string r = s;
    while (!r.empty() && MeasureRaw(f, size, (r + "…").c_str()).x > maxW) {
        while (!r.empty() && ((unsigned char)r.back() & 0xC0) == 0x80) r.pop_back();   // whole UTF-8 characters
        if (!r.empty()) r.pop_back();
    }
    return r + "…";
}

// ------------------------------------------------------------------ widgets
enum class Btn { Primary, Ghost, Subtle };

// Animated button: hover fades in, press sinks a little.
static bool Button(const char* label, ImVec2 size, Btn kind = Btn::Primary, bool enabled = true) {
    ImFont* f = F.semi;
    float fs = f->LegacySize;
    ImVec2 ts = Measure(f, fs, label);
    if (size.x <= 0) size.x = ts.x + 44 * S;
    size.x = std::max(size.x, ts.x + 28 * S);   // never cut the label (fixed widths, longer translations)
    if (size.y <= 0) size.y = (kind == Btn::Primary ? 46 : 40) * S;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(label, size) && enabled;
    ImGuiID id = ImGui::GetItemID();
    bool hov = enabled && ImGui::IsItemHovered();
    bool held = enabled && ImGui::IsItemActive();
    float h = Approach(id, hov ? 1.f : 0.f, 16.f);
    float pr = Approach(id + 1, held ? 1.f : 0.f, 24.f);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float inset = pr * 1.5f * S;
    ImVec2 a(p.x + inset, p.y + inset), b(p.x + size.x - inset, p.y + size.y - inset);
    float r = 11 * S;
    ImU32 bg, fg, border = 0;
    switch (kind) {
        case Btn::Primary:
            bg = enabled ? Mix(IM_COL32(236, 236, 236, 255), C_WHITE, h) : IM_COL32(60, 60, 60, 255);
            fg = enabled ? C_BLACK : C_DIM;
            if (h > 0.01f) dl->AddRect(ImVec2(a.x - 3 * S, a.y - 3 * S), ImVec2(b.x + 3 * S, b.y + 3 * S), A(IM_COL32(255, 255, 255, (int)(50 * h))), r + 3 * S, 0, 1.5f * S);
            break;
        case Btn::Ghost:
            bg = Mix(IM_COL32(255, 255, 255, 10), IM_COL32(255, 255, 255, 30), h);
            fg = enabled ? C_TEXT : C_FAINT;
            border = Mix(IM_COL32(255, 255, 255, 34), IM_COL32(255, 255, 255, 90), h);
            break;
        default:
            bg = Mix(IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 22), h);
            fg = Mix(C_DIM, C_TEXT, h);
            break;
    }
    dl->AddRectFilled(a, b, A(bg), r);
    if (border) dl->AddRect(a, b, A(border), r, 0, 1.f * S);
    dl->AddText(f, fs * S, ImVec2((a.x + b.x - ts.x) * 0.5f, (a.y + b.y - ts.y) * 0.5f), A(fg), T(label));
    return clicked;
}

static bool Switch(const char* id, bool* v) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 26 * S, w = 46 * S;
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    if (clicked) *v = !*v;
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGuiID aid = ImGui::GetItemID();
    float t = Approach(aid, *v ? 1.f : 0.f, 16.f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), A(Mix(IM_COL32(255, 255, 255, 26), C_WHITE, t)), h * 0.5f);
    float r = h * 0.5f - 4 * S;
    float x = p.x + h * 0.5f + t * (w - h);
    dl->AddCircleFilled(ImVec2(x, p.y + h * 0.5f + 1 * S), r, A(IM_COL32(0, 0, 0, 60)), 24);
    dl->AddCircleFilled(ImVec2(x, p.y + h * 0.5f), r, A(Mix(IM_COL32(170, 170, 170, 255), C_BLACK, t)), 24);
    return clicked;
}

// Title + description on the left, switch on the right.
static bool ToggleRow(const char* title, const char* desc, bool* v) {
    ImGui::PushID(title);
    float avail = ImGui::GetContentRegionAvail().x;
    ImVec2 start = ImGui::GetCursorPos();
    ImGui::PushFont(F.semi, F.semi->LegacySize);
    ImGui::TextUnformatted(T(title));
    ImGui::PopFont();
    if (desc && *desc) {
        ImGui::PushTextWrapPos(start.x + avail - 70 * S);
        ImGui::PushStyleColor(ImGuiCol_Text, C_DIM);
        ImGui::TextUnformatted(T(desc));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
    ImVec2 end = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(start.x + avail - 46 * S, start.y));
    bool ch = Switch("##sw", v);
    ImGui::SetCursorPos(end);
    ImGui::Dummy(ImVec2(0, 6 * S));
    ImGui::PopID();
    if (ch) Dirty();
    return ch;
}

// Pill selector; the white highlight slides between options.
static bool Segmented(const char* id, int* v, const char* const* labels, const int* values, int n) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 38 * S, padX = 16 * S, gap = 4 * S, total = 0;
    std::vector<float> ws(n), xs(n);
    for (int i = 0; i < n; ++i) { ws[i] = ImGui::CalcTextSize(T(labels[i])).x + padX * 2; xs[i] = total; total += ws[i] + gap; }
    total += gap;
    dl->AddRectFilled(p, ImVec2(p.x + total, p.y + h + gap * 2), A(IM_COL32(255, 255, 255, 14)), 12 * S);

    int sel = -1;
    for (int i = 0; i < n; ++i) if (*v == values[i]) sel = i;
    ImGuiID aid = ImGui::GetID("anim");
    float tx = sel >= 0 ? xs[sel] : 0, tw = sel >= 0 ? ws[sel] : 0;
    float ax = Approach(aid, tx, 18.f), aw = Approach(aid + 1, tw, 18.f);
    if (sel >= 0) dl->AddRectFilled(ImVec2(p.x + gap + ax, p.y + gap), ImVec2(p.x + gap + ax + aw, p.y + gap + h), A(C_WHITE), 9 * S);

    bool changed = false;
    for (int i = 0; i < n; ++i) {
        float x = p.x + gap + xs[i];
        ImGui::SetCursorScreenPos(ImVec2(x, p.y + gap));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("seg", ImVec2(ws[i], h))) { if (*v != values[i]) changed = true; *v = values[i]; }
        bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();
        // text colour follows the sliding pill
        float cover = Clamp01(1.f - std::fabs((ax - xs[i])) / std::max(1.f, ws[i]));
        ImVec2 ts = ImGui::CalcTextSize(T(labels[i]));
        ImU32 col = Mix(hov ? C_TEXT : C_DIM, C_BLACK, sel >= 0 ? cover : 0.f);
        dl->AddText(ImVec2(x + (ws[i] - ts.x) * 0.5f, p.y + gap + (h - ts.y) * 0.5f), A(col), T(labels[i]));
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(total, h + gap * 2));
    ImGui::PopID();
    if (changed) Dirty();
    return changed;
}

// ImGui does the dragging; we draw a fill bar, a round knob and the value on the right
// so the handle never covers the number.
static void DecorateSlider(float t, const char* value) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    bool hov = ImGui::IsItemHovered() || ImGui::IsItemActive();
    float k = Approach(ImGui::GetItemID() + 3, hov ? 1.f : 0.f);
    float sk = Approach(ImGui::GetItemID() + 5, Clamp01(t), 22.f);
    ImVec2 ts = ImGui::CalcTextSize(value);
    float trackR = b.x - ts.x - 26 * S;              // leave room for the number
    float cy = (a.y + b.y) * 0.5f;
    float x0 = a.x + 12 * S, x1 = std::max(x0 + 10 * S, trackR);
    float kx = x0 + (x1 - x0) * sk;
    dl->AddRectFilled(ImVec2(x0, cy - 2 * S), ImVec2(x1, cy + 2 * S), A(IM_COL32(255, 255, 255, 34)), 2 * S);
    dl->AddRectFilled(ImVec2(x0, cy - 2 * S), ImVec2(kx, cy + 2 * S), A(IM_COL32(255, 255, 255, 220)), 2 * S);
    dl->AddCircleFilled(ImVec2(kx, cy), (6.5f + 1.5f * k) * S, A(C_WHITE), 24);
    dl->AddText(ImVec2(b.x - ts.x - 12 * S, cy - ts.y * 0.5f), A(Mix(C_DIM, C_TEXT, k)), value);
}

static bool SliderCore(bool isInt, void* v, float lo, float hi, const char* fmt) {
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));   // value text drawn by DecorateSlider
    bool ch = isInt ? ImGui::SliderInt("##s", (int*)v, (int)lo, (int)hi, fmt) : ImGui::SliderFloat("##s", (float*)v, lo, hi, fmt);
    ImGui::PopStyleColor(3);
    char buf[64];
    float cur = isInt ? (float)*(int*)v : *(float*)v;
    if (isInt) snprintf(buf, sizeof buf, T(fmt), *(int*)v); else snprintf(buf, sizeof buf, T(fmt), *(float*)v);
    if (!strchr(fmt, '%')) snprintf(buf, sizeof buf, "%s", T(fmt));
    DecorateSlider((cur - lo) / std::max(1e-6f, hi - lo), buf);
    return ch;
}

static bool SliderRow(const char* label, float* v, float lo, float hi, const char* fmt, float labelW = 130) {
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    Text(F.semi, C_TEXT, "%s", label);
    ImGui::SameLine(labelW * S);
    ImGui::SetNextItemWidth(-1);
    bool ch = SliderCore(false, v, lo, hi, fmt);
    ImGui::PopID();
    if (ch) Dirty();
    return ch;
}

static bool SliderRowInt(const char* label, int* v, int lo, int hi, const char* fmt, float labelW = 130, float width = -1) {
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    Text(F.semi, C_TEXT, "%s", label);
    ImGui::SameLine(labelW * S);
    ImGui::SetNextItemWidth(width < 0 ? -1 : width * S);
    bool ch = SliderCore(true, v, (float)lo, (float)hi, fmt);
    ImGui::PopID();
    if (ch) Dirty();
    return ch;
}

// Home: "Good evening, Hails" + a short friendly line, instead of a plain page title.
static void GreetingHeader() {
    std::string nick; { std::lock_guard lk(config::Mutex()); nick = config::Get().profile.nickname; }
    Ent e = Enter(Since(g_pageT0), 0, 0.3f, -14 * S, true);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_pageAlpha * e.a);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + e.dx);
    ImGui::PushFont(F.title, F.title->LegacySize);
    ImGui::PushStyleColor(ImGuiCol_Text, C_TEXT);
    ImGui::TextUnformatted(lang::Greeting(nick).c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::PushFont(F.body, F.body->LegacySize);
    ImGui::PushStyleColor(ImGuiCol_Text, C_DIM);
    ImGui::TextUnformatted(lang::GreetingLine().c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, 14 * S));
}

// Cards fade + rise in one after another when a page opens.
static void BeginCard(const char* id, const char* heading = nullptr, const char* sub = nullptr) {
    Ent e = Enter(Since(g_pageT0), g_cardIdx * 0.05f, 0.35f, 18 * S);
    ++g_cardIdx;
    float cw = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + e.dx, ImGui::GetCursorPosY() + e.dy));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_pageAlpha * e.a);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, C_CARD);
    ImGui::PushStyleColor(ImGuiCol_Border, C_LINE);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22 * S, 20 * S));
    ImGui::BeginChild(id, ImVec2(cw, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (heading) {
        Text(F.tiny, C_DIM, "%s", heading);
        if (sub) { ImGui::SameLine(); Text(F.tiny, C_FAINT, "%s", sub); }
        ImGui::Dummy(ImVec2(0, 2 * S));
    }
}

static void EndCard() {
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, 8 * S));
}

static void Spark(ImDrawList* dl, ImVec2 a, ImVec2 b, const std::array<float, sysmon::kHistory>& h, ImU32 col, bool fill = false) {
    ImVec2 pts[sysmon::kHistory];
    for (int i = 0; i < sysmon::kHistory; ++i)
        pts[i] = ImVec2(a.x + (b.x - a.x) * i / (sysmon::kHistory - 1), b.y - (b.y - a.y) * Clamp01(h[i] / 100.f));
    if (fill)
        for (int i = 0; i + 1 < sysmon::kHistory; ++i)
            dl->AddQuadFilled(pts[i], pts[i + 1], ImVec2(pts[i + 1].x, b.y), ImVec2(pts[i].x, b.y), A(IM_COL32(255, 255, 255, 14)));
    dl->AddPolyline(pts, sysmon::kHistory, A(col), 0, 1.6f * S);
}

static void StatTile(const char* id, const char* label, const char* value, const char* sub,
                     const std::array<float, sysmon::kHistory>* hist, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 112 * S;
    ImGui::InvisibleButton(id, ImVec2(w, h));
    float hv = Approach(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.f : 0.f);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), A(Mix(C_CARD, IM_COL32(28, 28, 29, 230), hv)), 14 * S);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), A(Mix(C_LINE, IM_COL32(255, 255, 255, 50), hv)), 14 * S);
    float pad = 16 * S;
    TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + pad, p.y + pad), C_DIM, label);
    TextAt(dl, F.title, F.title->LegacySize, ImVec2(p.x + pad, p.y + pad + 18 * S), C_TEXT, value);
    TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + pad, p.y + h - pad - 14 * S), C_DIM, sub);
    if (hist) Spark(dl, ImVec2(p.x + w * 0.5f, p.y + pad + 22 * S), ImVec2(p.x + w - pad, p.y + h - pad - 22 * S), *hist, IM_COL32(255, 255, 255, 190), true);
}

static void ProgressBar(float frac, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 5 * S;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), A(IM_COL32(255, 255, 255, 30)), h);
    if (frac >= 0) {
        float f = Approach(ImGui::GetID("pb"), Clamp01(frac), 8.f);
        dl->AddRectFilled(p, ImVec2(p.x + w * f, p.y + h), A(C_WHITE), h);
    } else {
        float t = (float)fmod(ImGui::GetTime() * 0.7, 1.0);
        float x0 = p.x + w * std::max(0.f, t * 1.5f - 0.5f), x1 = p.x + w * std::min(1.f, t * 1.5f);
        dl->AddRectFilled(ImVec2(x0, p.y), ImVec2(x1, p.y + h), A(C_WHITE), h);
    }
    ImGui::Dummy(ImVec2(w, h));
}

// Eased mouse-wheel scrolling for the current child window (BeginChild with NoScrollWithMouse).
// Wheel over an inner list that scrolls by itself is left to that list. Anything else that moves
// the scroll (scrollbar drag, keyboard nav, SetScrollY) simply becomes the new resting point.
static void SmoothScroll() {
    ImGuiContext& g = *GImGui;
    ImGuiWindow* w = g.CurrentWindow;
    ImGuiStorage* st = ImGui::GetStateStorage();
    const ImGuiID tid = ImGui::GetID("##ss_target"), lid = ImGui::GetID("##ss_last");
    float target = st->GetFloat(tid, w->Scroll.y), last = st->GetFloat(lid, w->Scroll.y);
    if (std::fabs(w->Scroll.y - last) > 1.5f || ImGui::GetActiveID() == ImGui::GetWindowScrollbarID(w, ImGuiAxis_Y))
        target = w->Scroll.y;                                    // moved by something else
    bool mine = false;
    for (ImGuiWindow* h = g.HoveredWindow; h; h = h->ParentWindow) {
        if (h == w) { mine = true; break; }
        if (!(h->Flags & ImGuiWindowFlags_ChildWindow)) break;
        if (h->ScrollMax.y > 0 && !(h->Flags & ImGuiWindowFlags_NoScrollWithMouse)) break;   // a list with its own scroll
    }
    if (mine && g.IO.MouseWheel != 0 && !g.IO.KeyCtrl) target -= g.IO.MouseWheel * 110 * S;
    target = std::clamp(target, 0.f, w->ScrollMax.y);
    float cur = w->Scroll.y + (target - w->Scroll.y) * std::min(1.f, g.IO.DeltaTime * 14.f);
    if (std::fabs(target - cur) < 0.5f) cur = target;
    if (cur != w->Scroll.y) ImGui::SetScrollY(cur);
    st->SetFloat(tid, target);
    st->SetFloat(lid, cur);
}

static void PageHeader(const char* title, const char* sub) {
    Ent e = Enter(Since(g_pageT0), 0, 0.3f, -14 * S, true);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_pageAlpha * e.a);
    float y0 = ImGui::GetCursorPosY();
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + e.dx, y0 + e.dy));
    Text(F.title, C_TEXT, "%s", title);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + e.dx);
    Text(F.body, C_DIM, "%s", sub);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - e.dy);
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, 14 * S));
}

// The app icon, drawn (so it can animate): black rounded tile, hairline border, and four tilted
// Roblox-style blocks as white neon outlines (same proportions as res/app.ico).
static void NeonBlock(ImDrawList* dl, ImVec2 c, float half, float rad, float cs, float sn) {
    const int seg = 6;
    static const float kx[4] = { 1, -1, -1, 1 }, ky[4] = { 1, 1, -1, -1 };   // corner order, going round
    for (int k = 0; k < 4; ++k) {
        float cx = kx[k] * (half - rad), cy = ky[k] * (half - rad);
        float a0 = k * IM_PI * 0.5f;
        for (int i = 0; i <= seg; ++i) {
            float a = a0 + (IM_PI * 0.5f) * i / seg;
            float x = cx + std::cos(a) * rad, y = cy + std::sin(a) * rad;
            dl->PathLineTo(ImVec2(c.x + x * cs - y * sn, c.y + x * sn + y * cs));
        }
    }
}

static void Logo(ImDrawList* dl, ImVec2 c, float size, float alpha, float glow) {
    float r = size * 0.22f;
    ImVec2 a(c.x - size * 0.5f, c.y - size * 0.5f), b(c.x + size * 0.5f, c.y + size * 0.5f);
    for (int i = 0; i < 10; ++i) {
        float g = size * 0.08f * (i + 1) * glow;
        dl->AddRectFilled(ImVec2(a.x - g, a.y - g), ImVec2(b.x + g, b.y + g), IM_COL32(255, 255, 255, (int)(5 * alpha * glow)), r + g);
    }
    dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, (int)(255 * alpha)), r);
    dl->AddRect(a, b, IM_COL32(255, 255, 255, (int)(80 * alpha)), r, 0, std::max(1.f, size / 64.f));

    const float u = size / 984.f;                       // icon units -> pixels (res/app.ico's 984-unit tile)
    const float half = 150 * u, rad = 50 * u, off = 171 * u;
    const float ang = 15 * IM_PI / 180.f, cs = std::cos(ang), sn = std::sin(ang);
    const float core = std::max(1.3f, 20 * u);
    const float halo = Clamp01((size - 22.f) / 40.f);   // the neon glow only where there's room for it
    for (int q = 0; q < 4; ++q) {
        float ox = (q & 1 ? 1 : -1) * off, oy = (q & 2 ? 1 : -1) * off;
        ImVec2 bc(c.x + ox * cs - oy * sn, c.y + ox * sn + oy * cs);
        if (halo > 0)
            for (int k = 3; k >= 1; --k) {
                NeonBlock(dl, bc, half, rad, cs, sn);
                dl->PathStroke(IM_COL32(255, 255, 255, (int)(22 * alpha * halo)), ImDrawFlags_Closed, core + k * 7 * u * 2);
            }
        NeonBlock(dl, bc, half, rad, cs, sn);
        dl->PathStroke(IM_COL32(255, 255, 255, (int)(255 * alpha)), ImDrawFlags_Closed, core);
    }
}

static void LaunchStatusBlock(float w) {
    float frac = -1;
    std::string st = launcher::Status(&frac);
    std::string err = launcher::LastError();
    if (launcher::Busy()) {
        Text(F.body, C_TEXT, "%s", st.c_str());
        ProgressBar(frac, w);
    } else if (!err.empty()) {
        Text(F.semi, C_TEXT, "Launch failed");
        Wrapped(C_DIM, err.c_str(), ImGui::GetCursorPosX() + w);
    } else {
        auto cur = installer::Current();
        if (cur.ok) Text(F.body, C_DIM, "%s%s  ·  %s", cur.version.c_str(), cur.fallback ? " (borrowed install)" : "",
                         config::Get().autoUpdate ? "auto-update on" : "auto-update off");
        else Text(F.body, C_DIM, "Roblox will be installed on first launch");
    }
}

static bool LaunchBlocked() { return launcher::Busy() && !launcher::Updating(); }

// ------------------------------------------------------------------ filter previews
// A tiny procedurally drawn dark scene, run through the filter math.
static ImU32 FCol(const FilterPreset* f, int r, int g, int b) {
    float c[3] = { r / 255.f, g / 255.f, b / 255.f };
    if (f) filters::Preview(*f, c);
    return A(IM_COL32((int)(c[0] * 255), (int)(c[1] * 255), (int)(c[2] * 255), 255));
}

static void DarkScene(ImDrawList* dl, ImVec2 a, ImVec2 b, const FilterPreset* f, float rounding) {
    float w = b.x - a.x, h = b.y - a.y;
    dl->PushClipRect(a, b, true);
    // sky -> floor
    dl->AddRectFilledMultiColor(a, ImVec2(b.x, a.y + h * 0.6f), FCol(f, 10, 12, 22), FCol(f, 14, 14, 26), FCol(f, 4, 4, 8), FCol(f, 3, 3, 6));
    dl->AddRectFilledMultiColor(ImVec2(a.x, a.y + h * 0.6f), b, FCol(f, 16, 13, 10), FCol(f, 14, 12, 10), FCol(f, 5, 4, 4), FCol(f, 6, 5, 4));
    // moon, building, door, lit window, crate, figure
    dl->AddCircleFilled(ImVec2(a.x + w * 0.82f, a.y + h * 0.18f), h * 0.07f, FCol(f, 70, 72, 82), 24);
    dl->AddRectFilled(ImVec2(a.x + w * 0.08f, a.y + h * 0.25f), ImVec2(a.x + w * 0.42f, a.y + h * 0.62f), FCol(f, 20, 19, 22));
    dl->AddRectFilled(ImVec2(a.x + w * 0.20f, a.y + h * 0.42f), ImVec2(a.x + w * 0.27f, a.y + h * 0.62f), FCol(f, 34, 22, 14));
    dl->AddRectFilled(ImVec2(a.x + w * 0.12f, a.y + h * 0.31f), ImVec2(a.x + w * 0.17f, a.y + h * 0.37f), FCol(f, 60, 50, 22));
    dl->AddRectFilled(ImVec2(a.x + w * 0.55f, a.y + h * 0.66f), ImVec2(a.x + w * 0.68f, a.y + h * 0.82f), FCol(f, 28, 10, 9));
    ImVec2 fc(a.x + w * 0.80f, a.y + h * 0.58f);
    dl->AddCircleFilled(ImVec2(fc.x, fc.y - h * 0.10f), h * 0.045f, FCol(f, 24, 24, 30), 16);
    dl->AddRectFilled(ImVec2(fc.x - w * 0.025f, fc.y - h * 0.06f), ImVec2(fc.x + w * 0.025f, fc.y + h * 0.12f), FCol(f, 22, 22, 28), 3 * S);
    dl->PopClipRect();
    dl->AddRect(a, b, A(C_LINE), rounding);
}

// ------------------------------------------------------------------ pages
static void JumpBackIn();   // UIPages.inl
static void CrosshairCard(Config& c);
static void SpeedrunCard(Config& c);
static void NoticeBody(float wrapW, bool compact);
static void OfficialSource(float wrapW);   // UIExtras.inl
static void FingerprintRow();
static void AfkCard(Config& c);
static void BackupCard();
static void ToastLater(const std::string& s);
static void FlushToastLater();
static void OpenPalette();
bool PaletteOpen();
static bool g_palOpen = false;   // Ctrl+K palette (UIExtras.inl)
static void CommandPalette();
static void PageThemes(Config& c);   // UIThemes.inl
static void RunPalettePending();

static void PageHome(Config& c, const sysmon::Snapshot& s) {
    GreetingHeader();

    if (!protocol::IsDefault()) {
        BeginCard("deflt");
        std::string who = protocol::CurrentHandlerName();
        Text(F.semi, C_TEXT, "Noirstrap isn't your Roblox launcher yet");
        std::string msg = Fmt1("Games you join on roblox.com still open through %s. Make Noirstrap the default so every join gets multi-instance, the overlay and your tweaks.", who);
        Wrapped(C_DIM, msg.c_str());
        ImGui::Dummy(ImVec2(0, 4 * S));
        if (Button("Make Noirstrap the default", ImVec2(0, 0))) {
            std::string err;
            Toast(protocol::Register(err) ? "Noirstrap now opens Roblox links" : err);
        }
        EndCard();
    }

    BeginCard("hero");
    float w = ImGui::GetContentRegionAvail().x;
    Text(F.title, C_TEXT, "Roblox");
    LaunchStatusBlock(w * 0.6f);
    ImGui::Dummy(ImVec2(0, 8 * S));
    bool blocked = LaunchBlocked();
    if (Button(blocked ? "Working..." : (s.roblox.empty() ? "Launch Roblox" : "Launch another instance"), ImVec2(260 * S, 52 * S), Btn::Primary, !blocked))
        launcher::Queue("");
    ImGui::SameLine(0, 18 * S);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 15 * S);
    Text(F.body, C_DIM, c.multiInstance ? "Multi-instance on  ·  %d running" : "Multi-instance off  ·  %d running", (int)s.roblox.size());
    EndCard();

    JumpBackIn();

    // Live tiles
    {
        float t = EaseOut((Since(g_pageT0) - g_cardIdx * 0.05f) / 0.35f); ++g_cardIdx;
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_pageAlpha * t);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (1 - t) * 18 * S);
        float gap = 12 * S;
        float tw = (ImGui::GetContentRegionAvail().x - gap * 3) / 4;
        char v[64], sub[96];
        snprintf(v, sizeof v, "%.0f%%", s.cpuPct);
        if (s.cpuTempC > 0) snprintf(sub, sizeof sub, "%.0f°C  ·  %.1f GHz", s.cpuTempC, s.cpuMHz / 1000);
        else snprintf(sub, sizeof sub, T("%.1f GHz  ·  %d threads"), s.cpuMHz / 1000, s.cores);
        StatTile("t1", "CPU", v, sub, &s.cpuHist, tw); ImGui::SameLine(0, gap);
        snprintf(v, sizeof v, "%.0f%%", s.gpuPct);
        if (s.gpuTempC > 0) snprintf(sub, sizeof sub, "%.0f°C  ·  %.1f/%.0f GB", s.gpuTempC, s.vramUsedGB, s.vramTotalGB);
        else snprintf(sub, sizeof sub, T("%.1f / %.0f GB VRAM"), s.vramUsedGB, s.vramTotalGB);
        StatTile("t2", "GPU", v, sub, &s.gpuHist, tw); ImGui::SameLine(0, gap);
        snprintf(v, sizeof v, "%.1f GB", s.ramUsedGB);
        snprintf(sub, sizeof sub, T("of %.0f GB"), s.ramTotalGB);
        StatTile("t3", "MEMORY", v, sub, &s.ramHist, tw); ImGui::SameLine(0, gap);
        snprintf(v, sizeof v, "%d", (int)s.roblox.size());
        snprintf(sub, sizeof sub, s.roblox.empty() ? "no clients" : "%.1f GB in use", s.robloxRamMB / 1024);
        StatTile("t4", "INSTANCES", v, sub, nullptr, tw);
        ImGui::PopStyleVar();
        ImGui::Dummy(ImVec2(0, 8 * S));
    }

    BeginCard("quick", "QUICK SETTINGS");
    bool mi = c.multiInstance;
    if (ToggleRow("Multi-instance", "Run several Roblox clients at once, each on its own account.", &mi)) app::SetMultiInstance(mi);
    char ovDesc[128];
    snprintf(ovDesc, sizeof ovDesc, T("CPU, GPU, RAM and temperatures over the game. %s shows or hides it."), hotkeys::KeyName(c.overlayKey));
    ToggleRow("Performance overlay", ovDesc, &c.overlay);
    char fDesc[128];
    snprintf(fDesc, sizeof fDesc, T("Gamma / brightness presets for dark games. %s in game to switch."), hotkeys::FilterComboName(c.filterKey));
    ToggleRow("Screen filters", fDesc, &c.filtersEnabled);
    ToggleRow("Unlock FPS", "Raises Roblox's frame cap (set the limit under Performance).", &c.fpsUnlock);
    EndCard();
}

static const char* PrioName(DWORD p) {
    switch (p) {
        case IDLE_PRIORITY_CLASS: return T("Idle");
        case BELOW_NORMAL_PRIORITY_CLASS: return T("Below normal");
        case NORMAL_PRIORITY_CLASS: return T("Normal");
        case ABOVE_NORMAL_PRIORITY_CLASS: return T("Above normal");
        case HIGH_PRIORITY_CLASS: return T("High");
        case REALTIME_PRIORITY_CLASS: return T("Realtime");
    }
    return "—";
}

static void PagePerformance(Config& c) {
    PageHeader("Performance", "Frame rate, graphics and process tweaks. They take effect the next time a client starts.");

    BeginCard("fps", "FRAME RATE");
    ToggleRow("Unlock FPS", "Sets Roblox's own frame cap, so it works with the 2025 Fast Flag allowlist.", &c.fpsUnlock);
    if (c.fpsUnlock) {
        const char* labels[] = { "60", "120", "144", "165", "240", "Uncapped" };
        const int vals[] = { 60, 120, 144, 165, 240, 0 };
        Segmented("cap", &c.fpsCap, labels, vals, 6);
        ImGui::Dummy(ImVec2(0, 2 * S));
        SliderRowInt("Custom cap", &c.fpsCap, 0, 1000, c.fpsCap == 0 ? "Uncapped" : "%d FPS", 130, 320);
        Wrapped(C_FAINT, "Roblox officially stops at 240. Higher values only stick on clients that still read the old DFIntTaskSchedulerTargetFps flag.");
    }
    EndCard();

    BeginCard("presets", "PRESETS");
    Wrapped(C_DIM, "Potato mode sets every option below to its lightest setting. Reset puts the graphics back to Roblox's defaults.");
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (Button("Potato mode", ImVec2(0, 0))) {
        c.qualityOverride = true; c.qualityLevel = 1; c.textureQuality = 0; c.msaa = 0; c.lowMeshLod = true;
        c.noGrass = true; c.graySky = true; c.pauseVoxelizer = true; c.stripTextures = true; c.forceLowGraphicsSetting = true;
        Dirty(); Toast("Potato mode applied. Launch a client to try it.");
    }
    ImGui::SameLine(0, 10 * S);
    if (Button("Reset graphics", ImVec2(0, 46 * S), Btn::Ghost)) {
        c.renderer = 0; c.qualityOverride = false; c.qualityLevel = 1; c.textureQuality = -1; c.msaa = -1; c.lowMeshLod = false;
        c.noGrass = false; c.graySky = false; c.pauseVoxelizer = false; c.stripTextures = false; c.forceLowGraphicsSetting = false;
        Dirty(); Toast("Graphics reset to Roblox defaults");
    }
    EndCard();

    BeginCard("gfx", "GRAPHICS");
    Text(F.semi, C_TEXT, "Renderer");
    { const char* l[] = { "Auto", "Direct3D 11", "Vulkan", "OpenGL" }; const int v[] = { 0, 1, 2, 3 }; Segmented("rend", &c.renderer, l, v, 4); }
    ImGui::Dummy(ImVec2(0, 6 * S));
    Text(F.semi, C_TEXT, "Texture quality");
    { const char* l[] = { "Default", "Lowest", "Low", "Medium", "High" }; const int v[] = { -1, 0, 1, 2, 3 }; Segmented("tex", &c.textureQuality, l, v, 5); }
    ImGui::Dummy(ImVec2(0, 6 * S));
    Text(F.semi, C_TEXT, "Anti-aliasing (MSAA)");
    { const char* l[] = { "Default", "Off", "1x", "2x", "4x", "8x" }; const int v[] = { -1, 0, 1, 2, 4, 8 }; Segmented("msaa", &c.msaa, l, v, 6); }
    ImGui::Dummy(ImVec2(0, 10 * S));
    ToggleRow("Override render quality", "Locks the renderer to one quality level no matter what the in-game slider says.", &c.qualityOverride);
    if (c.qualityOverride) {
        SliderRowInt("Level", &c.qualityLevel, 1, 21, "Level %d", 130, 320);
        ImGui::Dummy(ImVec2(0, 4 * S));
    }
    ToggleRow("Remove textures", "Moves the client's built-in surface textures (plastic, water) out so they render flat. Most games stream their materials, so pair this with Texture quality: Lowest. Applied on the next cold launch.", &c.stripTextures);
    ToggleRow("Lowest mesh detail", "Always uses the lowest level of detail for unions and meshes.", &c.lowMeshLod);
    ToggleRow("No grass", "Removes terrain grass.", &c.noGrass);
    ToggleRow("Gray sky", "Replaces the skybox with flat gray.", &c.graySky);
    ToggleRow("Freeze voxel lighting", "Stops lighting voxel updates. Less CPU, but lighting won't react to moving objects.", &c.pauseVoxelizer);
    ToggleRow("Force in-game graphics to 1", "Writes Graphics Quality = 1 to Roblox's saved settings before launching.", &c.forceLowGraphicsSetting);
    ToggleRow("Disable DPI scaling", "Renders at native resolution on high-DPI screens (UI looks smaller).", &c.disableDpiScale);
    ToggleRow("Exclusive fullscreen", "Alt+Enter switches to true exclusive fullscreen instead of a borderless window. The overlay and filters panel can't draw over exclusive fullscreen.", &c.exclusiveFullscreen);
    EndCard();

    BeginCard("proc", "PROCESS");
    Text(F.semi, C_TEXT, "CPU priority");
    { const char* l[] = { "Normal", "Above normal", "High" }; const int v[] = { 0, 1, 2 }; Segmented("prio", &c.priority, l, v, 3); }
    ImGui::Dummy(ImVec2(0, 8 * S));
    ToggleRow("Use high-performance GPU", "Tells Windows to run Roblox on your dedicated GPU (on your laptop, the RTX instead of the integrated GPU).", &c.highPerfGpu);
    EndCard();

    BeginCard("adv", "CUSTOM FAST FLAGS");
    Wrapped(C_DIM, "A JSON object merged over everything above. Since Sept 2025 Roblox silently ignores flags that aren't on its allowlist.");
    ImGui::Dummy(ImVec2(0, 2 * S));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 140));
    if (ImGui::InputTextMultiline("##flags", &c.customFlags, ImVec2(-1, 120 * S))) Dirty();
    ImGui::PopStyleColor();
    std::string err;
    std::string preview = tweaks::BuildFlagsJson(c, &err);
    if (!err.empty()) Text(F.tiny, C_TEXT, "Invalid JSON, it will be ignored: %s", err.c_str());
    if (ImGui::TreeNode("Preview ClientAppSettings.json")) {
        ImGui::PushStyleColor(ImGuiCol_Text, C_DIM);
        ImGui::TextUnformatted(preview.c_str());
        ImGui::PopStyleColor();
        ImGui::TreePop();
    }
    EndCard();
}

// Shared editor for one preset (used by the Filters page and the in-game panel).
static void FilterEditor(Config& c, bool compact) {
    if (c.activeFilter < 0 || c.activeFilter >= (int)c.filters.size()) return;
    FilterPreset& f = c.filters[c.activeFilter];
    float lw = compact ? 104 : 130;
    ImGui::AlignTextToFramePadding();
    Text(F.semi, C_TEXT, "Name"); ImGui::SameLine(lw * S);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##name", &f.name)) Dirty();
    SliderRow("Gamma", &f.gamma, 0.5f, 3.0f, "%.2f", lw);
    SliderRow("Exposure", &f.exposure, 0.5f, 3.0f, "%.2fx", lw);
    SliderRow("Brightness", &f.brightness, -0.3f, 0.3f, "%+.2f", lw);
    SliderRow("Contrast", &f.contrast, 0.5f, 2.0f, "%.2f", lw);
    SliderRow("Saturation", &f.saturation, 0.0f, 2.0f, "%.2f", lw);
    SliderRow("Temperature", &f.temperature, -1.0f, 1.0f, "%+.2f", lw);
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (Button("New from this", ImVec2(0, 40 * S), Btn::Ghost)) {
        FilterPreset n = f; n.builtin = false; n.name = f.name + " copy";
        c.filters.push_back(n); c.activeFilter = (int)c.filters.size() - 1; Dirty();
        Toast(Fmt1("Created \"%s\"", n.name));
        return;
    }
    ImGui::SameLine(0, 8 * S);
    if (Button("Reset", ImVec2(0, 40 * S), Btn::Ghost)) {
        bool found = false;
        if (f.builtin) for (auto& d : config::DefaultFilters()) if (d.name == f.name) { f = d; found = true; }
        if (!found) { std::string n = f.name; bool b = f.builtin; f = FilterPreset(); f.name = n; f.builtin = b; }
        Dirty();
    }
    if (!f.builtin) {
        ImGui::SameLine(0, 8 * S);
        if (Button("Delete", ImVec2(0, 40 * S), Btn::Ghost)) {
            c.filters.erase(c.filters.begin() + c.activeFilter);
            c.activeFilter = std::clamp(c.activeFilter - 1, 0, (int)c.filters.size() - 1);
            Dirty();
        }
    }
}

// Selectable preset tile with a mini before/after scene.
static bool PresetTile(Config& c, int i, ImVec2 size, bool compact = false) {
    FilterPreset& f = c.filters[i];
    ImGui::PushID(i);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("tile", size);
    bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    bool on = c.activeFilter == i;
    float h = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
    float sel = Approach(ImGui::GetItemID() + 7, on ? 1.f : 0.f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 b(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, b, A(Mix(IM_COL32(255, 255, 255, 8), IM_COL32(255, 255, 255, 20), h)), 12 * S);
    dl->AddRect(p, b, A(Mix(C_LINE, C_WHITE, sel)), 12 * S, 0, (1.f + sel) * S);
    float pad = 8 * S;
    ImVec2 sa(p.x + pad, p.y + pad), sb(p.x + size.y * 1.55f - pad, b.y - pad);
    DarkScene(dl, sa, sb, &f, 8 * S);
    if (compact) {
        dl->PushClipRect(p, ImVec2(b.x - 22 * S, b.y), true);
        TextAt(dl, F.semi, F.semi->LegacySize, ImVec2(sb.x + 10 * S, p.y + (size.y - F.semi->LegacySize * S) * 0.5f), C_TEXT, f.name.c_str());
        dl->PopClipRect();
    } else {
        TextAt(dl, F.semi, F.semi->LegacySize, ImVec2(sb.x + 12 * S, p.y + size.y * 0.5f - 18 * S), C_TEXT, f.name.c_str());
        char d[64]; snprintf(d, sizeof d, "gamma %.2f  ·  sat %.2f", f.gamma, f.saturation);
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(sb.x + 12 * S, p.y + size.y * 0.5f + 4 * S), C_DIM, d);
    }
    if (on) dl->AddCircleFilled(ImVec2(b.x - 16 * S, p.y + 16 * S), 4 * S, A(C_WHITE), 12);
    ImGui::PopID();
    if (clicked) { c.activeFilter = i; Dirty(); }
    return clicked;
}

static void PageFilters(Config& c) {
    char sub[160];
    snprintf(sub, sizeof sub, T("Colour filters for Roblox, like NVIDIA's. Press %s in game to switch presets live."), hotkeys::FilterComboName(c.filterKey));
    PageHeader("Filters", sub);

    BeginCard("fon");
    ToggleRow("Enable filters", "Applies the selected preset to the screen Roblox is on.", &c.filtersEnabled);
    ToggleRow("Only while Roblox is in front", "Switches the filter off the moment you Alt+Tab away, so your desktop stays normal.", &c.filterOnlyRoblox);
    ImGui::Dummy(ImVec2(0, 2 * S));
    Text(F.semi, C_TEXT, "In-game panel shortcut");
    { const char* l[] = { "Alt + X", "Alt + G", "Ctrl + Shift + F" }; const int v[] = { 0, 1, 2 }; Segmented("fkey", &c.filterKey, l, v, 3); }
    EndCard();

    BeginCard("plist", "PRESETS");
    float avail = ImGui::GetContentRegionAvail().x;
    float gap = 10 * S;
    float tw = (avail - gap) / 2, th = 72 * S;
    for (int i = 0; i < (int)c.filters.size(); ++i) {
        if (i % 2) ImGui::SameLine(0, gap);
        PresetTile(c, i, ImVec2(tw, th));
    }
    ImGui::Dummy(ImVec2(0, 2 * S));
    if (Button("+ New preset", ImVec2(0, 42 * S), Btn::Ghost)) {
        FilterPreset n; n.name = "My filter " + std::to_string(c.filters.size());
        c.filters.push_back(n); c.activeFilter = (int)c.filters.size() - 1; Dirty();
    }
    ImGui::SameLine(0, 8 * S);
    if (Button("Restore built-ins", ImVec2(0, 42 * S), Btn::Subtle)) {
        auto defs = config::DefaultFilters();
        std::erase_if(c.filters, [](const FilterPreset& f) { return f.builtin; });
        c.filters.insert(c.filters.begin(), defs.begin(), defs.end());
        c.activeFilter = 1; Dirty();
    }
    EndCard();

    if (c.activeFilter >= 0 && c.activeFilter < (int)c.filters.size()) {
        BeginCard("edit", "EDIT", c.filters[c.activeFilter].name.c_str());
        float w = ImGui::GetContentRegionAvail().x;
        float pw = (w - 16 * S) / 2, ph = pw * 0.5f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        DarkScene(dl, p, ImVec2(p.x + pw, p.y + ph), nullptr, 10 * S);
        DarkScene(dl, ImVec2(p.x + pw + 16 * S, p.y), ImVec2(p.x + w, p.y + ph), &c.filters[c.activeFilter], 10 * S);
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + 10 * S, p.y + ph - 22 * S), C_DIM, "BEFORE");
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + pw + 26 * S, p.y + ph - 22 * S), C_TEXT, "AFTER");
        ImGui::Dummy(ImVec2(w, ph + 8 * S));
        FilterEditor(c, false);
        ImGui::Dummy(ImVec2(0, 4 * S));
        Button("Hold to test on screen", ImVec2(0, 46 * S), Btn::Primary);
        filters::SetPreview(ImGui::IsItemActive());
        ImGui::SameLine(0, 14 * S);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 13 * S);
        Text(F.tiny, C_DIM, "applies the preset to this monitor while held");
        EndCard();
    }

    BeginCard("glim", "WINDOWS GAMMA LIMIT");
    float k = filters::AppliedStrength();
    bool unlocked = filters::GammaRangeUnlocked();
    if (unlocked) Wrapped(C_DIM, "Full gamma range is unlocked. Strong presets apply at full strength.");
    else {
        Wrapped(C_DIM, "By default Windows refuses very strong gamma curves, and Noirstrap then applies the strongest version it accepts. "
                       "Unlocking needs admin once and takes effect after you sign out and back in.");
        if (filters::Active() && k < 0.999f) Text(F.semi, C_TEXT, "The current preset is running at %.0f%% strength.", k * 100);
        ImGui::Dummy(ImVec2(0, 4 * S));
        if (Button("Unlock full gamma range", ImVec2(0, 42 * S), Btn::Ghost))
            Toast(filters::UnlockGammaRange() ? "Unlocked. Sign out and back in to apply." : "Not unlocked (admin prompt was cancelled)");
    }
    EndCard();
}

static void OverlayPreview(const Config& c, const sysmon::Snapshot& s) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = 260 * S;
    std::vector<std::pair<std::string, std::string>> rows;
    char a[64], b[96];
    if (c.ovCpu) { snprintf(a, 64, "%.0f%%", s.cpuPct); snprintf(b, 96, c.ovTemps && s.cpuTempC > 0 ? "%.0f°C" : "", s.cpuTempC); rows.push_back({ "CPU", std::string(a) + "  " + b }); }
    if (c.ovGpu) { snprintf(a, 64, "%.0f%%", s.gpuPct); snprintf(b, 96, c.ovTemps && s.gpuTempC > 0 ? "%.0f°C" : "", s.gpuTempC); rows.push_back({ "GPU", std::string(a) + "  " + b }); }
    if (c.ovRam) { snprintf(a, 64, "%.1f / %.0f GB", s.ramUsedGB, s.ramTotalGB); rows.push_back({ "RAM", a }); }
    if (c.ovVram) { snprintf(a, 64, "%.1f / %.0f GB", s.vramUsedGB, s.vramTotalGB); rows.push_back({ "VRAM", a }); }
    if (c.ovRoblox) { snprintf(a, 64, T("%d inst  ·  %.1f GB"), (int)s.roblox.size(), s.robloxRamMB / 1024); rows.push_back({ "RBX", a }); }
    float h = 44 * S + rows.size() * 24 * S + (c.ovGraph ? 46 * S : 0);
    int alpha = std::clamp(c.overlayOpacity * 255 / 100, 40, 255);
    ImVec2 bb(p.x + w + 48 * S, p.y + h + 48 * S);
    DarkScene(dl, p, bb, nullptr, 12 * S);
    ImVec2 o(p.x + 24 * S, p.y + 24 * S);
    dl->AddRectFilled(o, ImVec2(o.x + w, o.y + h), A(IM_COL32(8, 8, 8, alpha)), 10 * S);
    dl->AddRect(o, ImVec2(o.x + w, o.y + h), A(IM_COL32(255, 255, 255, std::min(alpha, 70))), 10 * S);
    TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(o.x + 12 * S, o.y + 12 * S), C_TEXT, "N O I R");
    {
        char hint[32]; snprintf(hint, sizeof hint, T("%s to hide"), hotkeys::KeyName(c.overlayKey));
        ImVec2 hs = Measure(F.tiny, F.tiny->LegacySize * 0.92f, hint);
        TextAt(dl, F.tiny, F.tiny->LegacySize * 0.92f, ImVec2(o.x + w - 12 * S - hs.x, o.y + 13 * S), IM_COL32(115, 115, 115, 255), hint);
    }
    float y = o.y + 36 * S;
    for (auto& [l, v] : rows) {
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(o.x + 12 * S, y + 2 * S), C_DIM, l.c_str());
        TextAt(dl, F.semi, F.semi->LegacySize, ImVec2(o.x + 58 * S, y), C_TEXT, v.c_str());
        y += 24 * S;
    }
    if (c.ovGraph) {
        Spark(dl, ImVec2(o.x + 12 * S, y + 4 * S), ImVec2(o.x + w - 12 * S, y + 38 * S), s.gpuHist, IM_COL32(140, 140, 140, 200));
        Spark(dl, ImVec2(o.x + 12 * S, y + 4 * S), ImVec2(o.x + w - 12 * S, y + 38 * S), s.cpuHist, C_WHITE);
    }
    ImGui::Dummy(ImVec2(bb.x - p.x, bb.y - p.y));
}

static void PageOverlay(Config& c, const sysmon::Snapshot& s) {
    PageHeader("Overlay", "Anti-AFK, a stats panel, a crosshair, a stopwatch and timer, and a music panel over Roblox. They're separate windows, so nothing touches the game itself.");
    AfkCard(c);   // first on the page, so it's hard to miss

    BeginCard("ov");
    ToggleRow("Enable overlay", "Shows the stats panel. Use the key below to hide or show it while playing.", &c.overlay);
    ToggleRow("Only over Roblox", "Shows the panel only while a Roblox window is in front.", &c.overlayOnlyRoblox);
    ImGui::Dummy(ImVec2(0, 2 * S));
    Text(F.semi, C_TEXT, "Toggle key");
    { const char* l[] = { "F2", "F3", "F6", "F7", "F8", "Insert" }; const int v[] = { VK_F2, VK_F3, VK_F6, VK_F7, VK_F8, VK_INSERT };
      Segmented("ovkey", &c.overlayKey, l, v, 6); }
    Text(F.tiny, C_FAINT, "Roblox doesn't use these. The key is only captured while Roblox or Noirstrap is in front.");
    ImGui::Dummy(ImVec2(0, 6 * S));
    Text(F.semi, C_TEXT, "Position");
    {
        // a dragged overlay has no corner selected; picking one snaps it back
        const char* l[] = { "Top left", "Top right", "Bottom left", "Bottom right" }; const int v[] = { 0, 1, 2, 3 };
        bool custom = c.overlayFx >= 0;
        int corner = custom ? -1 : c.overlayCorner;
        if (Segmented("corner", &corner, l, v, 4)) { c.overlayCorner = corner; c.overlayFx = c.overlayFy = -1; }
        if (custom) Text(F.tiny, C_DIM, "Dragged to a custom spot. Pick a corner to snap it back.");
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    ToggleRow("Lock in place", c.overlayLocked
        ? "Click-through: mouse clicks always reach the game. Turn off to drag it around again."
        : "Off: grab the overlay anywhere and drag it over the game (it never takes focus from Roblox). Double-click it to snap back to its corner.",
        &c.overlayLocked);
    ImGui::Dummy(ImVec2(0, 2 * S));
    SliderRowInt("Opacity", &c.overlayOpacity, 20, 100, "%d%%", 130, 320);
    SliderRow("Size", &c.overlayScale, 0.7f, 1.8f, "%.1fx", 130);
    Text(F.tiny, C_DIM, overlay::Shown() ? "Currently shown" : "Currently hidden with the toggle key");
    EndCard();

    BeginCard("ovstats", "SHOW");
    ToggleRow("CPU usage", nullptr, &c.ovCpu);
    ToggleRow("GPU usage", nullptr, &c.ovGpu);
    ToggleRow("Temperatures", s.nvml ? "GPU temperature comes from the NVIDIA driver. CPU temperature comes from the ACPI thermal zone, which reads close to the CPU on most laptops." :
                                       "CPU temperature comes from the ACPI thermal zone. GPU temperature needs an NVIDIA GPU.", &c.ovTemps);
    ToggleRow("RAM", nullptr, &c.ovRam);
    ToggleRow("VRAM", nullptr, &c.ovVram);
    ToggleRow("Roblox usage", "Number of clients, their combined RAM and CPU.", &c.ovRoblox);
    ToggleRow("History graph", "The last 90 seconds of CPU (white) and GPU (gray).", &c.ovGraph);
    ToggleRow("Clock", nullptr, &c.ovClock);
    EndCard();

    BeginCard("prev", "PREVIEW");
    OverlayPreview(c, s);
    EndCard();

    CrosshairCard(c);
    SpeedrunCard(c);

    BeginCard("music", "MUSIC PANEL", "·  EXPERIMENTAL");
    ToggleRow("In-game music panel",
        "Press the shortcut in game to control what's playing in Spotify, YouTube Music (in any browser) or any player that shows up in the "
        "Windows volume flyout: cover art, timeline you can drag to seek, play/pause, skip, shuffle, repeat, and that app's volume next to Roblox's.",
        &c.music);
    if (c.music) {
        ImGui::Dummy(ImVec2(0, 2 * S));
        Text(F.semi, C_TEXT, "Shortcut");
        { const char* l[] = { "Alt + M", "Alt + N", "Ctrl + Shift + M" }; const int v[] = { 0, 1, 2 }; Segmented("mkey", &c.musicKey, l, v, 3); }
        Text(F.tiny, C_FAINT, "Drag the panel by its header to move it; it opens in the same spot next time. Space plays/pauses, arrows skip 10 s.");
        ImGui::Dummy(ImVec2(0, 4 * S));
        Wrapped(C_DIM, "Windows only shares the current song, not the queue or your playlists, so choosing a specific song still happens in the app. "
                       "Nothing signs in anywhere: players publish this to Windows themselves.");
        if (c.musicFx >= 0 && Button("Reset panel position", ImVec2(0, 40 * S), Btn::Ghost)) { c.musicFx = c.musicFy = -1; Dirty(); }
    }
    EndCard();

    if (c.music) {
        BeginCard("mlink", "BROWSER LINK", "·  YOUTUBE MUSIC + SPOTIFY");
        ToggleRow("Link your browser",
            "Adds Up next and Playlists to the music panel, so you can pick any song in your queue or start one of your playlists "
            "without leaving the game. Works with YouTube Music and the Spotify web player (open.spotify.com) through a small Noirstrap "
            "extension in your browser (Opera GX, Chrome, Edge, Brave...).",
            &c.musicLink);
        if (c.musicLink) {
            browserlink::State ls = browserlink::Get();
            bool tabOpen = !ls.tabs.empty();
            ImVec2 dp = ImGui::GetCursorScreenPos();
            ImDrawList* ddl = ImGui::GetWindowDrawList();
            ddl->AddCircleFilled(ImVec2(dp.x + 5 * S, dp.y + 9 * S), 4 * S, A(tabOpen ? C_WHITE : ls.connections ? C_DIM : C_FAINT), 16);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18 * S);
            std::string st = tabOpen ? Fmt1(ls.tabs[0].site == "spotify" ? "Linked: Spotify is open in %s" : "Linked: YouTube Music is open in %s", ls.tabs[0].browser)
                           : ls.connections ? std::string("Extension connected. Open music.youtube.com or open.spotify.com to finish.")
                           : !ls.listening ? std::string("Starting the link...") : std::string("Waiting for the extension. Set it up below (once).");
            Text(F.body, tabOpen ? C_TEXT : C_DIM, "%s", st.c_str());
            ImGui::Dummy(ImVec2(0, 6 * S));

            Text(F.semi, C_TEXT, "Set up the extension (once per browser)");
            Wrapped(C_DIM, "1.  Click \"Get the extension\". It saves the extension to a folder and opens it.\n"
                           "2.  Open your browser's extensions page: opera://extensions, chrome://extensions or edge://extensions.\n"
                           "3.  Turn on Developer mode, click \"Load unpacked\" and pick that MusicLink folder.\n"
                           "4.  Open (or reload) music.youtube.com or open.spotify.com. The dot above turns white.");
            ImGui::Dummy(ImVec2(0, 4 * S));
            static fs::path s_extDir;
            if (Button("Get the extension", ImVec2(0, 42 * S))) {
                std::string err;
                if (browserlink::WriteExtension(s_extDir, err)) { util::OpenInExplorer(s_extDir); Toast("Extension saved. Load the MusicLink folder in your browser."); }
                else Toast(err);
            }
            ImGui::SameLine(0, 8 * S);
            if (Button("Copy folder path", ImVec2(0, 42 * S), Btn::Ghost)) {
                std::string err;
                if (browserlink::WriteExtension(s_extDir, err)) { ImGui::SetClipboardText(util::Narrow(s_extDir.wstring()).c_str()); Toast("Folder path copied"); }
                else Toast(err);
            }
            ImGui::Dummy(ImVec2(0, 4 * S));
            Text(F.tiny, C_FAINT, "Noirstrap keeps that folder up to date. After an update, press reload on the extension in your browser's extensions page.");
            Text(F.tiny, C_FAINT, "Spotify: the Spotify desktop app works for play/pause/skip without any of this. Song picking needs the web player.");
            ImGui::Dummy(ImVec2(0, 2 * S));
            Wrapped(C_DIM, "Privacy: the extension only runs on music.youtube.com and open.spotify.com, reads the song list and the playlist names on screen, and sends "
                           "them to Noirstrap on this PC (127.0.0.1). It never reads your password, cookies or account, and Noirstrap only accepts "
                           "this one extension.");
        }
        EndCard();
    }
}

static void PageSettings(Config& c) {
    PageHeader("Settings", "Your profile, the default launcher, the Roblox install, and housekeeping.");

    BeginCard("profile", "PROFILE");
    Text(F.semi, C_TEXT, "Nickname");
    Text(F.tiny, C_DIM, "What Noirstrap calls you when it says hi.");
    ImGui::Dummy(ImVec2(0, 2 * S));
    ImGui::SetNextItemWidth(320 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14 * S, 11 * S));
    if (ImGui::InputTextWithHint("##nick", T("Your nickname"), &c.profile.nickname)) {
        if (c.profile.nickname.size() > 24) c.profile.nickname.resize(24);
        Dirty();
    }
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0, 6 * S));
    Text(F.semi, C_TEXT, "Language");
    {
        const char* l[] = { "English", "Español" }; const int v[] = { 0, 1 };
        if (Segmented("lang", &c.profile.lang, l, v, 2)) lang::Set(c.profile.lang);
    }
    EndCard();

    BeginCard("proto", "DEFAULT LAUNCHER");
    bool def = protocol::IsDefault();
    Text(F.semi, C_TEXT, def ? "Noirstrap opens Roblox links" : "Another launcher opens Roblox links");
    std::string prev = protocol::PreviousHandlerName();
    if (!prev.empty()) Text(F.body, C_DIM, "Before Noirstrap: %s", prev.c_str());
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (!def && Button("Make Noirstrap the default", ImVec2(0, 0))) {
        std::string err; Toast(protocol::Register(err) ? "Noirstrap now opens Roblox links" : err);
    }
    if (def && !prev.empty()) {
        std::string label = Fmt1("Switch back to %s", prev);
        if (Button(label.c_str(), ImVec2(0, 0), Btn::Ghost)) {
            if (!protocol::PreviousHandlerInstalled()) ImGui::OpenPopup("##prevgone");
            else { std::string err; Toast(protocol::Restore(err) ? Fmt1("%s opens Roblox links again", prev) : err); }
        }
    }

    // Warning when the launcher we'd hand links back to has been uninstalled
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(440 * S, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * S, 24 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(16, 16, 17, 250));
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 150));
    if (ImGui::BeginPopupModal("##prevgone", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        std::string who = prev.empty() ? std::string("The previous launcher") : prev;
        Text(F.semi, C_TEXT, "%s isn't installed anymore", who.c_str());
        ImGui::Dummy(ImVec2(0, 2 * S));
        std::string body = Fmt1("Noirstrap can't hand Roblox links back to %s because it was removed from this PC. Roblox links will keep opening in Noirstrap, and the option to switch back will be removed.", who);
        Wrapped(C_DIM, body.c_str());
        ImGui::Dummy(ImVec2(0, 10 * S));
        if (Button("OK", ImVec2(ImGui::GetContentRegionAvail().x, 44 * S)) || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
            protocol::ForgetPrevious();
            Toast(Fmt1("%s removed from Settings", who));
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    EndCard();

    BeginCard("inst", "ROBLOX INSTALL");
    auto cur = installer::Current();
    if (cur.ok) {
        Text(F.semi, C_TEXT, "%s", cur.version.c_str());
        Text(F.tiny, C_DIM, "%s", util::Narrow(cur.versionDir.wstring()).c_str());
    } else Text(F.body, C_DIM, "Not installed yet. It downloads from Roblox's servers on first launch.");
    if (launcher::Updating()) { float fr; Text(F.body, C_TEXT, "%s", launcher::Status(&fr).c_str()); }
    ImGui::Dummy(ImVec2(0, 4 * S));
    ToggleRow("Auto-update Roblox", "Checks for a new Roblox release every 5 minutes while Noirstrap runs and installs it in the background, so launches never wait on an update.", &c.autoUpdate);
    if (Button("Check now", ImVec2(0, 42 * S), Btn::Ghost)) { launcher::QueueUpdateCheck(); Toast("Checking for a new Roblox release"); }
    ImGui::SameLine(0, 8 * S);
    if (Button("Open folder", ImVec2(0, 42 * S), Btn::Ghost) && cur.ok) util::OpenInExplorer(cur.versionDir);
    ImGui::SameLine(0, 8 * S);
    if (Button("Reinstall Roblox", ImVec2(0, 42 * S), Btn::Ghost)) {
        if (sysmon::RobloxCount() > 0) Toast("Close every Roblox client first");
        else { std::string err; Toast(installer::Wipe(err) ? "Removed. The next launch does a fresh install." : err); }
    }
    EndCard();

    BeginCard("discord", "DISCORD");
    ToggleRow("Discord presence", "Shows on your Discord profile that you're playing Roblox through Noirstrap. Needs the Discord app open on this PC.", &c.discordPresence);
    if (c.discordPresence) {
        ToggleRow("Show the game you're playing", "Adds the game's name, icon, creator and a \"View game\" button. With several clients open it shows the one you were last focused on.", &c.discordShowGame);
        if (c.discordShowGame)
            ToggleRow("Join server button", "Adds a button that drops friends into your exact server. Anyone who can see your Discord profile can use it.", &c.games.discordJoin);
        discord::State ds = discord::GetState();
        bool good = ds == discord::State::Connected;
        float pulse = good ? 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 3.f) : 0.f;
        ImVec2 dp = ImGui::GetCursorScreenPos();
        ImDrawList* ddl = ImGui::GetWindowDrawList();
        ddl->AddCircleFilled(ImVec2(dp.x + 5 * S, dp.y + 9 * S), (4 + 3 * pulse) * S, A(IM_COL32(255, 255, 255, (int)(40 * pulse))), 16);
        ddl->AddCircleFilled(ImVec2(dp.x + 5 * S, dp.y + 9 * S), 4 * S, A(good ? C_WHITE : C_FAINT), 16);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18 * S);
        Text(F.body, good ? C_TEXT : C_DIM, "%s", discord::Describe().c_str());
    }
    EndCard();

    BeginCard("misc", "BEHAVIOUR");
    ToggleRow("Start menu", "Shows the Launch / Settings screen when you open Noirstrap. Off goes straight to these settings.", &c.showStartMenu);
    ToggleRow("Hide when Roblox opens", "When you launch from this window, Noirstrap moves to the tray once the game is up. Open it again from the tray icon.", &c.hideOnLaunch);
    ToggleRow("Close when idle", "After a launch, Noirstrap exits by itself once every Roblox client has closed (unless you opened these settings).", &c.exitWhenIdle);
    ImGui::Dummy(ImVec2(0, 2 * S));
    if (Button("Open data folder", ImVec2(0, 42 * S), Btn::Ghost)) util::OpenInExplorer(util::AppDir());
    ImGui::SameLine(0, 8 * S);
    if (Button("Open log", ImVec2(0, 42 * S), Btn::Ghost)) util::OpenInExplorer(util::AppDir() / L"noirstrap.log");
    ImGui::SameLine(0, 8 * S);
    if (Button("Uninstall Noirstrap", ImVec2(0, 42 * S), Btn::Subtle)) {
        // Runs the uninstaller as its own process (it asks to confirm, then tells us to quit).
        std::wstring args = L"--uninstall";
        if (util::Sandboxed()) args += L" --sandbox \"" + util::LocalAppData().parent_path().wstring() + L"\"";
        ShellExecuteW(nullptr, L"open", util::ExePath().c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
    }
    EndCard();

    BackupCard();

    BeginCard("av", "SAFETY");
    NoticeBody(ImGui::GetContentRegionAvail().x, true);
    EndCard();

    BeginCard("about", "ABOUT");
    {
        float bwn = std::max(120 * S, Measure(F.semi, F.semi->LegacySize, "What's new").x + 32 * S);
        ImVec2 top = ImGui::GetCursorPos();
        Text(F.semi, C_TEXT, "Noirstrap %s", setup::kVersion);
        Text(F.tiny, C_FAINT, "%s", T("Roblox, in black and white."));
        ImVec2 after = ImGui::GetCursorPos();
        ImGui::SetCursorPos(ImVec2(top.x + ImGui::GetContentRegionAvail().x - bwn, top.y));
        if (Button("What's new", ImVec2(bwn, 40 * S), Btn::Ghost)) app::OpenWhatsNew();
        ImGui::SetCursorPos(after);
        ImGui::Dummy(ImVec2(0, 2 * S));
    }
    // updates for Noirstrap itself
    ToggleRow("Update Noirstrap automatically", "Checks GitHub every few hours. A new version is downloaded, checked against GitHub's fingerprint, and installed while no Roblox is open and this window is closed.", &c.selfUpdate);
    {
        auto st = selfupdate::GetState();
        std::string msg = selfupdate::Message();
        if (st == selfupdate::State::Downloading) { char b[24]; snprintf(b, sizeof b, "  %d%%", (int)(selfupdate::Progress() * 100)); msg += b; }
        if (st == selfupdate::State::Ready) msg = Fmt1("Noirstrap %s is ready to install.", selfupdate::Latest());
        if (!msg.empty()) Text(F.body, st == selfupdate::State::Ready ? C_TEXT : C_DIM, "%s", msg.c_str());
        if (st == selfupdate::State::Ready) {
            if (Button("Update now", ImVec2(0, 42 * S), Btn::Primary)) selfupdate::InstallNow();
        } else if (Button("Check for updates", ImVec2(0, 42 * S), Btn::Ghost, st != selfupdate::State::Checking && st != selfupdate::State::Downloading))
            selfupdate::InstallNow();   // checks, then installs straight away if there's something new
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    Wrapped(C_DIM, "An unofficial Roblox bootstrapper. Downloads the client straight from Roblox's CDN, needs no account, and never touches your login. Not affiliated with Roblox Corporation.");
    ImGui::Dummy(ImVec2(0, 2 * S));
    Wrapped(C_FAINT, "The fonts in Mods are free fonts from Google Fonts under the SIL Open Font License. Server locations come from ipinfo.io (only the game server's address is sent).");
    ImGui::Dummy(ImVec2(0, 8 * S));
    FingerprintRow();
    ImGui::Dummy(ImVec2(0, 4 * S));
    Wrapped(C_FAINT, "© 2026 Noirstrap. All rights reserved. Not affiliated with Roblox Corporation.");
    EndCard();
}

#include "UIPages.inl"

// ------------------------------------------------------------------ shell
enum Page { kHome, kGames, kInstances, kPerformance, kFilters, kOverlay, kReplay, kMods, kThemes, kSettings, kPageCount };
static const char* kPages[] = { "Home", "Games", "Instances", "Performance", "Filters", "Overlay", "Replay", "Mods", "Themes", "Settings" };

static void Sidebar(float h, const sysmon::Snapshot& s) {
    float w = 228 * S;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();
    dl->AddRectFilled(o, ImVec2(o.x + w, o.y + h), A(IM_COL32(0, 0, 0, 120)));
    dl->AddLine(ImVec2(o.x + w, o.y), ImVec2(o.x + w, o.y + h), A(C_LINE));

    Logo(dl, ImVec2(o.x + 44 * S, o.y + 46 * S), 34 * S, ImGui::GetStyle().Alpha, 0.f);
    TextAt(dl, F.brand, F.brand->LegacySize, ImVec2(o.x + 70 * S, o.y + 32 * S), C_WHITE, "NOIR");
    float bw = Measure(F.brand, F.brand->LegacySize, "NOIR").x;
    TextAt(dl, F.brand, F.brand->LegacySize, ImVec2(o.x + 70 * S + bw + 2 * S, o.y + 32 * S), C_FAINT, "strap");

    float y0 = 108 * S, step = 52 * S, ih = 46 * S;
    float ind = Approach(ImGui::GetID("navind"), y0 + g_page * step, 16.f);
    dl->AddRectFilled(ImVec2(o.x + 14 * S, o.y + ind), ImVec2(o.x + w - 14 * S, o.y + ind + ih), A(IM_COL32(255, 255, 255, 22)), 11 * S);
    dl->AddRectFilled(ImVec2(o.x + 14 * S, o.y + ind + 12 * S), ImVec2(o.x + 17 * S, o.y + ind + ih - 12 * S), A(C_WHITE), 2 * S);

    for (int i = 0; i < kPageCount; ++i) {
        float y = y0 + i * step;
        ImGui::SetCursorPos(ImVec2(14 * S, y));
        ImGui::PushID(i);
        bool clicked = ImGui::InvisibleButton("nav", ImVec2(w - 28 * S, ih));
        bool hov = ImGui::IsItemHovered();
        float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
        ImGui::PopID();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (clicked && g_page != i) { g_page = i; g_pageT0 = ImGui::GetTime(); }
        bool on = g_page == i;
        ImFont* f = on ? F.semi : F.body;
        float fs = f->LegacySize * 1.06f;
        dl->AddText(f, fs * S, ImVec2(o.x + 34 * S + hv * 4 * S, o.y + y + (ih - fs * S) * 0.5f), A(on ? C_TEXT : Mix(C_DIM, C_TEXT, hv)), T(kPages[i]));
        if (i == kInstances && !s.roblox.empty()) {
            char n[8]; snprintf(n, 8, "%d", (int)s.roblox.size());
            ImVec2 ts = ImGui::CalcTextSize(n);
            ImVec2 pa(o.x + w - 30 * S - ts.x - 12 * S, o.y + y + 12 * S), pb(o.x + w - 30 * S, o.y + y + ih - 12 * S);
            dl->AddRectFilled(pa, pb, A(C_WHITE), 11 * S);
            dl->AddText(ImVec2(pa.x + 6 * S, pa.y + (pb.y - pa.y - ts.y) * 0.5f), A(C_BLACK), n);
        }
        if (i == kReplay && replay::GetState() == replay::State::Recording) {   // red-free "recording" dot: white, pulsing
            float pl = 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 3.f);
            dl->AddCircleFilled(ImVec2(o.x + w - 36 * S, o.y + y + ih * 0.5f), (3.5f + pl * 2.f) * S, A(IM_COL32(255, 255, 255, (int)(50 * pl))), 12);
            dl->AddCircleFilled(ImVec2(o.x + w - 36 * S, o.y + y + ih * 0.5f), 3.5f * S, A(C_WHITE), 12);
        }
        if (i == kFilters && config::Get().filtersEnabled)
            dl->AddCircleFilled(ImVec2(o.x + w - 36 * S, o.y + y + ih * 0.5f), 3.5f * S, A(filters::Active() ? C_WHITE : C_FAINT), 12);
    }

    {   // search (Ctrl+K)
        float py = h - 86 * S - 52 * S;
        ImGui::SetCursorPos(ImVec2(14 * S, py));
        bool clicked = ImGui::InvisibleButton("search", ImVec2(w - 28 * S, 38 * S));
        bool hov = ImGui::IsItemHovered();
        float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (clicked) OpenPalette();
        ImVec2 a(o.x + 14 * S, o.y + py), b(o.x + w - 14 * S, o.y + py + 38 * S);
        dl->AddRectFilled(a, b, A(IM_COL32(255, 255, 255, (int)(10 + 12 * hv))), 10 * S);
        dl->AddRect(a, b, A(IM_COL32(255, 255, 255, (int)(26 + 30 * hv))), 10 * S);
        ImVec2 mc(a.x + 20 * S, a.y + 19 * S);
        ImU32 ic = A(Mix(C_DIM, C_TEXT, hv));
        dl->AddCircle(ImVec2(mc.x - 1.5f * S, mc.y - 1.5f * S), 5 * S, ic, 16, 1.4f * S);
        dl->AddLine(ImVec2(mc.x + 2 * S, mc.y + 2 * S), ImVec2(mc.x + 5.5f * S, mc.y + 5.5f * S), ic, 1.6f * S);
        TextAt(dl, F.body, F.body->LegacySize, ImVec2(a.x + 34 * S, a.y + (38 * S - F.body->LegacySize * S) * 0.5f - 1 * S), Mix(C_DIM, C_TEXT, hv), "Search");
        const char* kc = "Ctrl K";
        ImVec2 ks = MeasureRaw(F.tiny, F.tiny->LegacySize, kc);
        ImVec2 ka(b.x - 12 * S - ks.x - 12 * S, a.y + 9 * S), kb(b.x - 12 * S, b.y - 9 * S);
        dl->AddRect(ka, kb, A(IM_COL32(255, 255, 255, 46)), 5 * S);
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(ka.x + 6 * S, ka.y + (kb.y - ka.y - ks.y) * 0.5f), C_DIM, kc);
    }

    Config& c = config::Get();
    float fy = o.y + h - 86 * S;
    dl->AddLine(ImVec2(o.x + 22 * S, fy), ImVec2(o.x + w - 22 * S, fy), A(C_LINE));
    char line1[64]; snprintf(line1, sizeof line1, T("%d running"), (int)s.roblox.size());
    float pulse = s.roblox.empty() ? 0.f : 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 3.f);
    dl->AddCircleFilled(ImVec2(o.x + 28 * S, fy + 28 * S), (4.f + pulse * 3.f) * S, A(IM_COL32(255, 255, 255, (int)(40 * pulse))), 16);
    dl->AddCircleFilled(ImVec2(o.x + 28 * S, fy + 28 * S), 4 * S, A(s.roblox.empty() ? C_FAINT : C_WHITE), 16);
    TextAt(dl, F.semi, F.semi->LegacySize, ImVec2(o.x + 42 * S, fy + 18 * S), C_TEXT, line1);
    TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(o.x + 24 * S, fy + 48 * S), C_FAINT, c.multiInstance ? "multi-instance on" : "multi-instance off");
}

static void TitleButtons(float winW, bool closeHidesOnly = true) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();
    float bw = 48 * S, bh = 38 * S;
    for (int i = 0; i < 2; ++i) {
        if (!closeHidesOnly && i == 0) continue;  // panel: close only
        float x = winW - bw * (2 - i);
        ImGui::SetCursorPos(ImVec2(x, 0));
        ImGui::PushID(100 + i);
        bool clicked = ImGui::InvisibleButton("tb", ImVec2(bw, bh));
        bool hov = ImGui::IsItemHovered();
        float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f, 20.f);
        ImGui::PopID();
        ImVec2 a(o.x + x, o.y), b(o.x + x + bw, o.y + bh);
        dl->AddRectFilled(a, b, A(i == 1 ? IM_COL32(255, 255, 255, (int)(255 * hv)) : IM_COL32(255, 255, 255, (int)(26 * hv))));
        ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        ImU32 col = A(i == 1 ? Mix(C_DIM, C_BLACK, hv) : Mix(C_DIM, C_TEXT, hv));
        float r = 5.5f * S;
        if (i == 0) dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), col, 1.3f * S);
        else { dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col, 1.3f * S); dl->AddLine(ImVec2(c.x + r, c.y - r), ImVec2(c.x - r, c.y + r), col, 1.3f * S); }
        if (clicked) { if (i == 0) app::Minimize(); else if (closeHidesOnly) app::HideToTray(); else app::ClosePanel(); }
    }
}

static void DrawToast(float left) {
    ImGuiIO& io = ImGui::GetIO();
    float t = Since(g_toastAt);
    if (t > 3.2f || g_toast.empty()) return;
    float in = EaseOutBack(t / 0.35f), out = 1.f - Clamp01((t - 2.8f) / 0.4f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImVec2 ts = ImGui::CalcTextSize(g_toast.c_str());
    float w = ts.x + 40 * S, h = 44 * S;
    float y = io.DisplaySize.y - (h + 26 * S) * in * out;
    ImVec2 a(left + (io.DisplaySize.x - left - w) * 0.5f, y);
    int al = (int)(255 * out);
    dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), IM_COL32(255, 255, 255, al), 12 * S);
    dl->AddText(ImVec2(a.x + 20 * S, a.y + (h - ts.y) * 0.5f), IM_COL32(0, 0, 0, al), g_toast.c_str());
}

static void RootBegin(const char* name) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
    ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    Backdrop(ImGui::GetBackgroundDrawList(), ImVec2(0, 0), io.DisplaySize);
}

void Draw() {
    ImGuiIO& io = ImGui::GetIO();
    RunPalettePending();
    FlushToastLater();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_K, false)) { if (PaletteOpen()) g_palOpen = false; else OpenPalette(); }
    RootBegin("##root");
    sysmon::Snapshot s = sysmon::Get();

    std::lock_guard lk(config::Mutex());
    Config& c = config::Get();

    // whole-window fade when the app opens
    float open = EaseOut(Since(g_animT0) / 0.4f);
    g_pageAlpha = open;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, open);
    Sidebar(io.DisplaySize.y, s);
    ImGui::PopStyleVar();

    float side = 228 * S;
    float pageT = EaseOut(Since(g_pageT0) / 0.3f);
    ImGui::SetCursorPos(ImVec2(side, 38 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(40 * S, 6 * S));
    ImGui::BeginChild("##page", ImVec2(io.DisplaySize.x - side, io.DisplaySize.y - 38 * S), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    SmoothScroll();
    if (Since(g_pageT0) < 0.05f) ImGui::SetScrollY(0);
    if (g_testScroll >= 0 && ImGui::GetTime() > 1.0) ImGui::SetScrollY(std::min(g_testScroll * S, ImGui::GetScrollMaxY()));
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (1.f - pageT) * 10 * S);
    g_cardIdx = 0;
    switch (g_page) {
        case kHome: PageHome(c, s); break;
        case kGames: PageGames(c, s); break;
        case kInstances: PageInstances(c, s); break;
        case kPerformance: PagePerformance(c); break;
        case kFilters: PageFilters(c); break;
        case kOverlay: PageOverlay(c, s); break;
        case kReplay: PageReplay(c); break;
        case kMods: PageMods(c); break;
        case kThemes: PageThemes(c); break;
        case kSettings: PageSettings(c); break;
    }
    if (g_page != kFilters) filters::SetPreview(false);
    if (g_page != kReplay && clipedit::IsOpen()) clipedit::Close();
    ImGui::Dummy(ImVec2(0, 28 * S));
    ImGui::EndChild();

    TitleButtons(io.DisplaySize.x);
    DrawToast(side);
    ImGui::End();
    CommandPalette();
}

// Window-mode transitions (start menu -> settings and so on): main.cpp morphs the window and sets
// how much of it is covered; the cover carries a small mark while the window changes size.
static float g_cover = 0;
void SetCover(float a) { g_cover = a; }
void DrawCover() {
    if (g_cover <= 0.002f) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImVec2 D = ImGui::GetIO().DisplaySize;
    dl->AddRectFilled(ImVec2(0, 0), D, IM_COL32(8, 8, 9, (int)(255 * g_cover)));
    float la = Clamp01((g_cover - 0.55f) / 0.45f);
    if (la > 0) Logo(dl, ImVec2(D.x * 0.5f, D.y * 0.5f), 40 * S, la, 0.3f * la);
}

static ImRect g_startLink;
static double g_launchT0 = -10, g_readyT0 = -10;   // start menu launch scene: began / Roblox's window appeared
static bool g_wasLaunching = false;
void LaunchReady() { g_readyT0 = ImGui::GetTime(); }

static float EaseInOut3(float t) { t = Clamp01(t); return t < 0.5f ? 4 * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) * 0.5f; }

// "Launch Roblox" on the start menu: the card fades into a centred scene (icon in an orbiting ring,
// the launcher's status underneath, a progress arc while Roblox downloads) that holds until Roblox's
// window shows up, then the ring closes, the icon pops and everything fades out before the card tucks away.
static void LaunchScene(ImDrawList* dl, float W, float H) {
    const float t = Since(g_launchT0), now = (float)ImGui::GetTime();
    const bool ready = g_readyT0 > 0;
    const float rt = ready ? Since(g_readyT0) : 0.f;
    const float in = EaseOut(t / 0.45f);
    const float out = ready ? EaseInOut3((rt - 0.3f) / 0.4f) : 0.f;
    const float ca = in * (1.f - out);
    std::string err = launcher::LastError();
    const bool failed = !err.empty() && !launcher::Busy();

    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(8, 8, 9, (int)(255 * in)));
    const ImVec2 c(W * 0.5f, H * 0.40f);
    RadialGlow(dl, c, W * 0.5f, (int)(22 * ca));
    for (int i = 0; i < 26; ++i) {   // a little dust, like the intro
        float hx = std::fmod(i * 0.6180339f, 1.f), hy = std::fmod(i * 0.7548776f + 0.3f, 1.f);
        float x = hx * W + std::sin(now * 0.5f + i) * 5 * S;
        float y = std::fmod(hy * (H + 20 * S) - now * (5 + (i % 5) * 3) * S + (H + 20 * S) * 50, H + 20 * S) - 10 * S;
        float tw = 0.4f + 0.6f * (0.5f + 0.5f * std::sin(now * (1.3f + (i % 4) * 0.6f) + i));
        dl->AddCircleFilled(ImVec2(x, y), (0.8f + (i % 3) * 0.5f) * S, IM_COL32(255, 255, 255, (int)(55 * tw * ca)), 8);
    }

    // ring: download progress when there is one, an orbit while it waits, a full circle once Roblox is up
    float frac = -1;
    std::string msg = lang::T(launcher::Status(&frac));
    const float R = 46 * S;
    dl->AddCircle(c, R, IM_COL32(255, 255, 255, (int)(22 * ca)), 72, 1.5f * S);
    if (ready) {
        float f = EaseOut(rt / 0.3f);
        dl->PathArcTo(c, R, -IM_PI * 0.5f, -IM_PI * 0.5f + IM_PI * 2 * f, 72);
        dl->PathStroke(IM_COL32(255, 255, 255, (int)(240 * ca)), 0, 2.2f * S);
    } else if (!failed) {
        if (frac >= 0 && launcher::Busy()) {
            float f = Approach(ImGui::GetID("launchfrac"), Clamp01(frac), 6.f);
            if (f > 0.003f) {
                dl->PathArcTo(c, R, -IM_PI * 0.5f, -IM_PI * 0.5f + IM_PI * 2 * f, 72);
                dl->PathStroke(IM_COL32(255, 255, 255, (int)(235 * ca)), 0, 2.2f * S);
            }
        } else {
            float a0 = now * 3.0f, len = 1.0f + 0.5f * std::sin(now * 1.7f);
            dl->PathArcTo(c, R, a0, a0 + len, 32);
            dl->PathStroke(IM_COL32(255, 255, 255, (int)(235 * ca)), 0, 2.2f * S);
        }
        float a1 = -now * 1.4f;
        dl->PathArcTo(c, R + 8 * S, a1, a1 + 0.6f, 20);
        dl->PathStroke(IM_COL32(255, 255, 255, (int)(60 * ca)), 0, 1.2f * S);
    }
    float pop = ready ? EaseOutBack(rt / 0.35f) : 0.f;
    float land = EaseOutBack(t / 0.5f);
    float glow = ready ? 0.7f * (1.f - out) : 0.16f + 0.1f * std::sin(now * 2.2f);
    Logo(dl, c, 50 * S * (0.88f + 0.12f * land) * (1.f + 0.12f * pop), ca, glow);

    if (failed) {
        const char* title = T("Couldn't launch Roblox");
        ImVec2 ts = MeasureRaw(F.semi, F.semi->LegacySize, title);
        TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2((W - ts.x) * 0.5f, c.y + R + 16 * S), C_TEXT, title);
        float ew = std::min(W - 80 * S, 460 * S);
        ImGui::SetCursorPos(ImVec2((W - ew) * 0.5f, c.y + R + 40 * S));
        ImGui::PushFont(F.tiny, F.tiny->LegacySize);
        Wrapped(C_DIM, err.c_str(), (W - ew) * 0.5f + ew);
        ImGui::PopFont();
        float bw = 140 * S, gap = 10 * S, by = H - 58 * S;
        ImGui::SetCursorPos(ImVec2(W * 0.5f - bw - gap * 0.5f, by));
        if (Button("Try again", ImVec2(bw, 40 * S), Btn::Primary)) { launcher::ClearError(); g_launchT0 = ImGui::GetTime(); app::LaunchFromStart(); }
        ImGui::SetCursorPos(ImVec2(W * 0.5f + gap * 0.5f, by));
        if (Button("Back", ImVec2(bw, 40 * S), Btn::Ghost)) app::BackToStart();
        return;
    }
    // status under the ring, crossfading when it changes
    {
        std::string line = ready ? std::string(T("Roblox is open")) : msg;
        float ta = EaseOut((t - 0.15f) / 0.4f) * (1.f - out);
        float fs = F.semi->LegacySize * 1.05f;
        line = Ellipsize(F.semi, fs, line, W - 60 * S);
        ImVec2 ts = MeasureRaw(F.semi, fs, line.c_str());
        TextAtRaw(dl, F.semi, fs, ImVec2((W - ts.x) * 0.5f, c.y + R + 18 * S), IM_COL32(245, 245, 245, (int)(255 * ta)), line.c_str());
    }
}   // "What's new" link on the start menu (inside the window's drag area)
bool OverStartLink(float x, float y) { return g_startLink.Contains(ImVec2(x, y)); }

// ------------------------------------------------------------------ start menu
// Small two-column card: icon + name on the left, the two choices stacked on the right.
// Motion is restrained: content fades in, icon eases in from the left with one soft sheen,
// name follows, buttons slide in from the right, a hairline draws across the bottom.
void DrawStart() {
    ImGuiIO& io = ImGui::GetIO();
    RootBegin("##start");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float t = Since(g_animT0);
    float W = io.DisplaySize.x, H = io.DisplaySize.y;
    dl->AddRect(ImVec2(0, 0), io.DisplaySize, C_LINE);

    sysmon::Snapshot s = sysmon::Get();
    bool running = !s.roblox.empty();
    float colX = 252 * S;                       // left column width

    // ---- icon
    Ent ei = StartEnter(t, 0, 0.55f, -16 * S, true);
    float it = ei.a;
    float isz = 64 * S * (0.92f + 0.08f * it);
    ImVec2 ic(40 * S + 32 * S + ei.dx, H * 0.5f - 40 * S + ei.dy);
    Logo(dl, ic, isz, it, 0.f);
    // one sheen pass across the tile
    float sh = (t - 0.45f) / 0.7f;
    if (sh > 0.f && sh < 1.f) {
        ImVec2 a(ic.x - isz * 0.5f, ic.y - isz * 0.5f), b(ic.x + isz * 0.5f, ic.y + isz * 0.5f);
        float x = a.x - isz * 0.4f + (isz * 1.8f) * EaseOut(sh), bw = isz * 0.35f;
        dl->PushClipRect(a, b, true);
        dl->AddRectFilledMultiColor(ImVec2(x - bw, a.y), ImVec2(x, b.y), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 46), IM_COL32(255, 255, 255, 46), IM_COL32(255, 255, 255, 0));
        dl->AddRectFilledMultiColor(ImVec2(x, a.y), ImVec2(x + bw, b.y), IM_COL32(255, 255, 255, 46), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 46));
        dl->PopClipRect();
    }

    // ---- name + status, under the icon
    Ent en = StartEnter(t, 0.18f, 0.45f, 10 * S, true), es = StartEnter(t, 0.30f, 0.45f, 10 * S, true);
    float nt = en.a, st2 = es.a;
    float nx = 40 * S + en.dx, ny = H * 0.5f - 40 * S + 44 * S;
    dl->AddText(F.brand, F.brand->LegacySize * S, ImVec2(nx, ny + en.dy), IM_COL32(255, 255, 255, (int)(255 * nt)), "NOIR");
    float bwid = Measure(F.brand, F.brand->LegacySize, "NOIR").x;
    dl->AddText(F.brand, F.brand->LegacySize * S, ImVec2(nx + bwid + 2 * S, ny), IM_COL32(120, 120, 120, (int)(255 * st2)), "strap");
    {   // version, dim and tiny under the name, then a "What's new" link
        char ver[32]; snprintf(ver, sizeof ver, "v%s  ·  ", setup::kVersion);
        float vfs = F.tiny->LegacySize * 0.92f * S;
        ImVec2 vp(nx + 1 * S, ny + 32 * S);
        dl->AddText(F.tiny, vfs, vp, IM_COL32(95, 95, 95, (int)(255 * st2)), ver);
        float vw = F.tiny->CalcTextSizeA(vfs, FLT_MAX, 0, ver).x;
        const char* wn = T("What's new");
        ImVec2 ws = F.tiny->CalcTextSizeA(vfs, FLT_MAX, 0, wn);
        ImVec2 la(vp.x + vw - 3 * S, vp.y - 3 * S), lb(vp.x + vw + ws.x + 12 * S, vp.y + ws.y + 3 * S);
        ImGui::SetCursorScreenPos(la);
        if (ImGui::InvisibleButton("##whatsnew", ImVec2(lb.x - la.x, lb.y - la.y)) && !app::StartLaunching()) app::OpenWhatsNew();
        bool hv = ImGui::IsItemHovered();
        if (hv) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        float k = Approach(ImGui::GetItemID(), hv ? 1.f : 0.f, 16.f);
        g_startLink = ImRect(la, lb);
        ImU32 lc = Mix(IM_COL32(160, 160, 160, 255), C_WHITE, k);
        dl->AddText(F.tiny, vfs, ImVec2(vp.x + vw, vp.y), (lc & ~IM_COL32_A_MASK) | ((ImU32)(255 * st2) << IM_COL32_A_SHIFT), wn);
        float ux = vp.x + vw + ws.x * k;
        dl->AddLine(ImVec2(vp.x + vw, vp.y + ws.y + 1 * S), ImVec2(ux, vp.y + ws.y + 1 * S), IM_COL32(255, 255, 255, (int)(200 * k * st2)), 1.f);
        // small arrow that nudges right on hover
        float ax = vp.x + vw + ws.x + 4 * S + k * 2 * S, ay = vp.y + ws.y * 0.55f;
        ImU32 ac = IM_COL32(200, 200, 200, (int)(255 * st2 * (0.6f + 0.4f * k)));
        dl->AddLine(ImVec2(ax, ay - 3 * S), ImVec2(ax + 3 * S, ay), ac, 1.2f * S);
        dl->AddLine(ImVec2(ax + 3 * S, ay), ImVec2(ax, ay + 3 * S), ac, 1.2f * S);
    }
    char line[96];
    if (running) snprintf(line, sizeof line, T("%d running"), (int)s.roblox.size());
    else if (!installer::Current().ok) snprintf(line, sizeof line, T("Roblox not installed yet"));
    else snprintf(line, sizeof line, "%s", T(config::Get().multiInstance ? "multi-instance on" : "ready"));
    float lt = StartEnter(t, 0.4f, 0.45f, 0).a;
    ImVec2 lp(40 * S, ny + 56 * S);
    if (running) {
        float pulse = 0.5f + 0.5f * std::sin(t * 3.f);
        dl->AddCircleFilled(ImVec2(lp.x + 4 * S, lp.y + 8 * S), (4 + 3 * pulse) * S, IM_COL32(255, 255, 255, (int)(40 * pulse * lt)), 16);
        dl->AddCircleFilled(ImVec2(lp.x + 4 * S, lp.y + 8 * S), 4 * S, IM_COL32(255, 255, 255, (int)(255 * lt)), 16);
        lp.x += 14 * S;
    }
    dl->AddText(F.tiny, F.tiny->LegacySize * S, lp, IM_COL32(140, 140, 140, (int)(255 * lt)), line);

    // ---- divider
    float dv = EaseOut((t - 0.1f) / 0.5f);
    float dyc = H * 0.5f, dh = (H - 72 * S) * 0.5f * dv;
    dl->AddLine(ImVec2(colX, dyc - dh), ImVec2(colX, dyc + dh), IM_COL32(255, 255, 255, 22), 1.f);

    // ---- right column: choices, or launch progress
    float rx = colX + 28 * S, rw = W - rx - 32 * S;
    float bh = 50 * S, gap = 12 * S;
    float by = H - 34 * S - bh * 2 - gap;
    {   // greeting
        Ent eg = StartEnter(t, 0.2f, 0.5f, 12 * S, true), em = StartEnter(t, 0.32f, 0.5f, 12 * S, true);
        float gt = eg.a;
        std::string nick; { std::lock_guard lk(config::Mutex()); nick = config::Get().profile.nickname; }
        float gfs = F.semi->LegacySize * 1.18f;
        std::string g = Ellipsize(F.semi, gfs, lang::Greeting(nick), rw);
        std::string m = Ellipsize(F.tiny, F.tiny->LegacySize, lang::GreetingLine(), rw);
        dl->AddText(F.semi, gfs * S, ImVec2(rx + eg.dx, 36 * S + eg.dy), IM_COL32(245, 245, 245, (int)(255 * gt)), g.c_str());
        float mt = em.a;
        dl->AddText(F.tiny, F.tiny->LegacySize * S, ImVec2(rx + em.dx, 64 * S + em.dy), IM_COL32(140, 140, 140, (int)(255 * mt)), m.c_str());
    }
    const bool launching = app::StartLaunching();
    if (launching && !g_wasLaunching) { g_launchT0 = ImGui::GetTime(); g_readyT0 = -10; }
    g_wasLaunching = launching;
    if (!launching) {
        bool installed = installer::Current().ok;
        const char* first = running ? "Launch another instance" : installed ? "Launch Roblox" : "Install & launch Roblox";
        Ent e1 = StartEnter(t, 0.25f, 0.45f, 18 * S, true), e2 = StartEnter(t, 0.35f, 0.45f, 18 * S, true);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, e1.a);
        ImGui::SetCursorPos(ImVec2(rx + e1.dx, by + e1.dy));
        if (Button(first, ImVec2(rw, bh), Btn::Primary, !LaunchBlocked())) app::LaunchFromStart();
        ImGui::PopStyleVar();
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, e2.a);
        ImGui::SetCursorPos(ImVec2(rx + e2.dx, by + bh + gap + e2.dy));
        if (Button("Strapper settings", ImVec2(rw, bh), Btn::Ghost)) app::OpenSettings();
        ImGui::PopStyleVar();
    }

    // ---- hairline that draws across the bottom once, then settles
    float hl = EaseOut((t - 0.2f) / 0.8f);
    int ha = (int)(120 - 90 * EaseOut((t - 1.0f) / 0.8f));
    dl->AddLine(ImVec2(0, H - 1), ImVec2(W * hl, H - 1), IM_COL32(255, 255, 255, std::max(0, ha)), 1.f);

    if (launching) LaunchScene(dl, W, H);   // takes over the whole card until Roblox's window is up

    TitleButtons(W);
    DrawToast(0);
    ImGui::End();
}

#include "UIPremium.inl"   // launch intro, What's new, updater screen
#include "UIExtras.inl"    // anti-AFK, backup, official source, command palette
#include "UIThemes.inl"    // themes page

// ------------------------------------------------------------------ first-run setup
static int g_setupStep = 0;
static double g_stepT0 = 0;
static std::string g_setupNick;
static bool g_setupFocus = false;

void DrawSetup() {
    ImGuiIO& io = ImGui::GetIO();
    RootBegin("##setup");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y, pad = 40 * S;
    dl->AddRect(ImVec2(0, 0), io.DisplaySize, C_LINE);
    std::lock_guard lk(config::Mutex());
    Config& c = config::Get();
    const float t = Since(g_animT0), st = EaseOut(Since(g_stepT0) / 0.4f);
    const float in = EaseOut(t / 0.45f);

    // header: icon + name, step dots on the right
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, in);
    Logo(dl, ImVec2(pad + 13 * S, 36 * S), 26 * S, in, 0.f);
    TextAt(dl, F.semi, F.semi->LegacySize, ImVec2(pad + 36 * S, 25 * S), C_TEXT, "Noirstrap");
    for (int i = 0; i < 3 && !c.profile.setupDone; ++i) {
        float on = Approach(ImGui::GetID(i == 0 ? "dot0" : i == 1 ? "dot1" : "dot2"), g_setupStep == i ? 1.f : 0.f, 14.f);
        float dw = (8 + 16 * on) * S, dx = W - pad - 98 * S + i * 34 * S;
        dl->AddRectFilled(ImVec2(dx, 32 * S), ImVec2(dx + dw, 40 * S), A(Mix(IM_COL32(255, 255, 255, 50), C_WHITE, on)), 4 * S);
    }
    ImGui::PopStyleVar();

    // content slides in from the right on every step
    const float x0 = pad + (1 - st) * 28 * S, cw = W - pad * 2;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, in * st);
    ImGui::SetCursorPos(ImVec2(x0, 82 * S));
    ImGui::BeginGroup();
    if (g_setupStep == 0) {
        Text(F.title, C_TEXT, "Welcome to Noirstrap");
        ImGui::SetCursorPosX(x0);
        Wrapped(C_DIM, "Two quick things and you're in. You can change both later in Settings.", x0 + cw);
        ImGui::Dummy(ImVec2(0, 14 * S));
        ImGui::SetCursorPosX(x0);
        Text(F.tiny, C_DIM, "LANGUAGE");
        ImGui::Dummy(ImVec2(0, 2 * S));
        const char* names[] = { "English", "Español" };
        const char* subs[] = { "EN", "ES" };
        float bw = (cw - 12 * S) * 0.5f, bh = 74 * S;
        ImVec2 p = ImVec2(x0, ImGui::GetCursorPosY());
        for (int i = 0; i < 2; ++i) {
            ImVec2 a(p.x + i * (bw + 12 * S), p.y), b(a.x + bw, a.y + bh);
            ImGui::SetCursorPos(a);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("lang", ImVec2(bw, bh))) { c.profile.lang = i; lang::Set(i); Dirty(); }
            bool hov = ImGui::IsItemHovered();
            float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f), sel = Approach(ImGui::GetItemID() + 1, c.profile.lang == i ? 1.f : 0.f, 14.f);
            ImGui::PopID();
            if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            dl->AddRectFilled(a, b, A(Mix(Mix(IM_COL32(255, 255, 255, 10), IM_COL32(255, 255, 255, 24), hv), C_WHITE, sel)), 14 * S);
            dl->AddRect(a, b, A(Mix(IM_COL32(255, 255, 255, 40), C_WHITE, sel)), 14 * S);
            ImU32 fg = Mix(C_TEXT, C_BLACK, sel), dim = Mix(C_DIM, IM_COL32(80, 80, 80, 255), sel);
            TextAtRaw(dl, F.semi, F.semi->LegacySize * 1.15f, ImVec2(a.x + 18 * S, a.y + 16 * S), fg, names[i]);
            TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(a.x + 18 * S, a.y + 44 * S), dim, subs[i]);
            if (sel > 0.01f) {   // check mark
                ImVec2 cc(b.x - 24 * S, a.y + bh * 0.5f);
                dl->AddCircleFilled(cc, 11 * S, A(IM_COL32(0, 0, 0, (int)(255 * sel))), 24);
                dl->AddLine(ImVec2(cc.x - 5 * S, cc.y), ImVec2(cc.x - 1.5f * S, cc.y + 3.5f * S), A(IM_COL32(255, 255, 255, (int)(255 * sel))), 2 * S);
                dl->AddLine(ImVec2(cc.x - 1.5f * S, cc.y + 3.5f * S), ImVec2(cc.x + 5 * S, cc.y - 4 * S), A(IM_COL32(255, 255, 255, (int)(255 * sel))), 2 * S);
            }
        }
        ImGui::SetCursorPos(ImVec2(W - pad - 180 * S, H - pad - 48 * S));
        if (Button("Continue", ImVec2(180 * S, 48 * S)) || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
            g_setupStep = 1; g_stepT0 = ImGui::GetTime(); g_setupFocus = true;
            if (g_setupNick.empty()) g_setupNick = c.profile.nickname;
        }
    } else if (g_setupStep == 1) {
        Text(F.title, C_TEXT, "What should we call you?");
        ImGui::SetCursorPosX(x0);
        Wrapped(C_DIM, "Noirstrap greets you by this name. Leave it empty if you'd rather not.", x0 + cw);
        ImGui::Dummy(ImVec2(0, 12 * S));
        ImGui::SetCursorPosX(x0);
        ImGui::SetNextItemWidth(cw);
        ImGui::PushFont(F.semi, F.semi->LegacySize * 1.1f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16 * S, 13 * S));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12 * S);
        if (g_setupFocus) { ImGui::SetKeyboardFocusHere(); g_setupFocus = false; }
        bool enter = ImGui::InputTextWithHint("##setupnick", T("Nickname"), &g_setupNick, ImGuiInputTextFlags_EnterReturnsTrue);
        if (g_setupNick.size() > 24) g_setupNick.resize(24);
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 10 * S));
        // live preview of the greeting
        ImGui::SetCursorPosX(x0);
        Text(F.tiny, C_DIM, "PREVIEW");
        std::string nick = g_setupNick;
        while (!nick.empty() && nick.back() == ' ') nick.pop_back();
        ImVec2 pp = ImGui::GetCursorScreenPos();
        TextAtRaw(dl, F.semi, F.semi->LegacySize * 1.1f, ImVec2(x0, pp.y + 2 * S), C_TEXT, Ellipsize(F.semi, F.semi->LegacySize * 1.1f, lang::Greeting(nick), cw).c_str());
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(x0, pp.y + 28 * S), C_DIM, lang::GreetingLine().c_str());

        ImGui::SetCursorPos(ImVec2(pad, H - pad - 48 * S));
        if (Button("Back", ImVec2(120 * S, 48 * S), Btn::Ghost)) { g_setupStep = 0; g_stepT0 = ImGui::GetTime(); }
        ImGui::SetCursorPos(ImVec2(W - pad - 180 * S, H - pad - 48 * S));
        if (Button(c.profile.noticeSeen ? "Let's go" : "Next", ImVec2(180 * S, 48 * S)) || enter) {
            c.profile.nickname = nick;
            Dirty();
            if (c.profile.noticeSeen) { c.profile.setupDone = true; c.profile.lastVersion = setup::kVersion; app::FinishSetup(); }
            else { g_setupStep = 2; g_stepT0 = ImGui::GetTime(); }
        }
    } else {
        // A note from the developer: why antivirus software may flag Noirstrap, and what to do
        Text(F.title, C_TEXT, "A note from the developer");
        ImGui::SetCursorPosX(x0);
        ImGui::Dummy(ImVec2(0, 2 * S));
        // scrolls when it doesn't fit above the buttons
        ImGui::SetCursorPosX(x0 - 4 * S);
        float listH = H - pad - 48 * S - 14 * S - ImGui::GetCursorPosY();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4 * S, 2 * S));
        ImGui::BeginChild("##notice", ImVec2(cw + 8 * S, listH), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        SmoothScroll();
        NoticeBody(cw - 14 * S, false);
        ImGui::Dummy(ImVec2(0, 6 * S));
        ImGui::EndChild();
        if (!c.profile.setupDone) {
            ImGui::SetCursorPos(ImVec2(pad, H - pad - 48 * S));
            if (Button("Back", ImVec2(120 * S, 48 * S), Btn::Ghost)) { g_setupStep = 1; g_stepT0 = ImGui::GetTime(); }
        }
        ImGui::SetCursorPos(ImVec2(W - pad - 200 * S, H - pad - 48 * S));
        if (Button("I understand", ImVec2(200 * S, 48 * S))) {
            if (!c.profile.setupDone) c.profile.lastVersion = setup::kVersion;   // brand new: nothing is "new" yet
            c.profile.noticeSeen = true;
            c.profile.setupDone = true;
            Dirty();
            app::FinishSetup();
        }
    }
    ImGui::EndGroup();
    ImGui::PopStyleVar();

    TitleButtons(W);
    ImGui::End();
}

void DrawSplash() {
    ImGuiIO& io = ImGui::GetIO();
    RootBegin("##splash");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float t = Since(g_animT0);
    dl->AddRect(ImVec2(0, 0), io.DisplaySize, C_LINE);
    float pad = 30 * S;
    float pop = EaseOutBack(t / 0.5f);
    Logo(dl, ImVec2(pad + 26 * S, pad + 26 * S), 52 * S * (0.75f + 0.25f * pop), Clamp01(t / 0.3f), 0.3f + 0.3f * std::sin(t * 2.f));
    float tt = EaseOut((t - 0.15f) / 0.4f);
    dl->AddText(F.brand, F.brand->LegacySize * S, ImVec2(pad + 68 * S + (1 - tt) * 10 * S, pad + 10 * S), IM_COL32(255, 255, 255, (int)(255 * tt)), "NOIR");
    float bw = Measure(F.brand, F.brand->LegacySize, "NOIR").x;
    dl->AddText(F.brand, F.brand->LegacySize * S, ImVec2(pad + 70 * S + bw + (1 - tt) * 10 * S, pad + 10 * S), IM_COL32(120, 120, 120, (int)(255 * tt)), "strap");

    ImGui::SetCursorPos(ImVec2(pad, 104 * S));
    float w = io.DisplaySize.x - pad * 2;
    std::string err = launcher::LastError();
    if (!err.empty() && !launcher::Busy()) {
        Text(F.semi, C_TEXT, "Couldn't launch Roblox");
        Wrapped(C_DIM, err.c_str(), pad + w);
    } else {
        float frac = -1;
        std::string st = launcher::Status(&frac);
        Text(F.semi, C_TEXT, "%s", st.c_str());
        ImGui::Dummy(ImVec2(0, 6 * S));
        ImGui::SetCursorPosX(pad);
        ProgressBar(launcher::Busy() ? frac : 1.f, w);
    }
    TitleButtons(io.DisplaySize.x);
    ImGui::End();
}

// ------------------------------------------------------------------ in-game filter panel
void DrawPanel() {
    ImGuiIO& io = ImGui::GetIO();
    RootBegin("##panel");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float t = EaseOut(Since(g_animT0) / 0.3f);
    dl->AddRect(ImVec2(0, 0), io.DisplaySize, IM_COL32(255, 255, 255, 40));

    std::lock_guard lk(config::Mutex());
    Config& c = config::Get();

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
    float pad = 24 * S;
    Logo(dl, ImVec2(pad + 16 * S, 34 * S), 32 * S, t, 0.f);
    dl->AddText(F.title, F.title->LegacySize * S * 0.8f, ImVec2(pad + 42 * S, 20 * S), A(C_TEXT), T("Filters"));
    char hint[64]; snprintf(hint, sizeof hint, T("%s or Esc to close"), hotkeys::FilterComboName(c.filterKey));
    dl->AddText(F.tiny, F.tiny->LegacySize * S, ImVec2(pad, 62 * S), A(C_DIM), hint);

    ImGui::SetCursorPos(ImVec2(0, 86 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, 4 * S));
    ImGui::BeginChild("##pbody", ImVec2(io.DisplaySize.x, io.DisplaySize.y - 86 * S), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    g_pageAlpha = t;
    g_cardIdx = 0;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (1 - t) * 16 * S);

    ToggleRow("Filters on", nullptr, &c.filtersEnabled);
    if (c.filtersEnabled && filters::Active() && filters::AppliedStrength() < 0.999f)
        Text(F.tiny, C_DIM, "Windows limits this preset to %.0f%% (unlock in Filters).", filters::AppliedStrength() * 100);
    ImGui::Dummy(ImVec2(0, 2 * S));
    float w = ImGui::GetContentRegionAvail().x;
    float cw = (w - 8 * S) / 2;
    for (int i = 0; i < (int)c.filters.size(); ++i) {
        if (i % 2) ImGui::SameLine(0, 8 * S);
        if (PresetTile(c, i, ImVec2(cw, 50 * S), true) && !c.filtersEnabled) c.filtersEnabled = true;
    }
    ImGui::Dummy(ImVec2(0, 6 * S));
    Text(F.tiny, C_DIM, "ADJUST");
    FilterEditor(c, true);
    ImGui::Dummy(ImVec2(0, 16 * S));
    ImGui::EndChild();
    ImGui::PopStyleVar();

    TitleButtons(io.DisplaySize.x, false);
    DrawToast(0);
    ImGui::End();
}

// ------------------------------------------------------------------ in-game music panel (experimental)
static std::map<uint64_t, ID3D11ShaderResourceView*> g_tex;   // art key * 2 (+1 = blurred copy)

static ID3D11ShaderResourceView* MakeTex(int w, int h, const uint8_t* rgba) {
    ID3D11Device* dev = app::Device();
    if (!dev || w <= 0 || h <= 0) return nullptr;
    D3D11_TEXTURE2D_DESC d{};
    d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_IMMUTABLE; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd{ rgba, (UINT)w * 4, 0 };
    ID3D11Texture2D* t = nullptr;
    if (FAILED(dev->CreateTexture2D(&d, &sd, &t))) return nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    dev->CreateShaderResourceView(t, nullptr, &srv);
    t->Release();
    return srv;
}

static ImTextureID ArtTex(uint64_t key, bool blur) {
    if (!key) return 0;
    uint64_t k = key * 2 + (blur ? 1 : 0);
    auto it = g_tex.find(k);
    if (it == g_tex.end()) {
        media::Art a;
        if (!media::GetArt(key, a)) return 0;
        it = g_tex.emplace(k, blur ? MakeTex(a.bw, a.bh, a.blur.data()) : MakeTex(a.w, a.h, a.rgba.data())).first;
    }
    return (ImTextureID)(intptr_t)it->second;
}

static std::string Clock(double s) {
    int t = (int)std::max(0.0, s);
    char b[24];
    if (t >= 3600) snprintf(b, sizeof b, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
    else snprintf(b, sizeof b, "%d:%02d", t / 60, t % 60);
    return b;
}

enum class Ico { Play, Pause, Next, Prev, Shuffle, Repeat, RepeatOne, Note, Minimize, Expand, Close, Chevron };

static void DrawIcon(ImDrawList* dl, Ico ic, ImVec2 c, float s, ImU32 col) {
    float lw = std::max(1.5f * S, s * 0.16f);
    auto arrow = [&](ImVec2 tip, float dir) {   // small filled head pointing left (-1) or right (+1)
        dl->AddTriangleFilled(ImVec2(tip.x + dir * s * 0.28f, tip.y), ImVec2(tip.x - dir * s * 0.02f, tip.y - s * 0.24f),
                              ImVec2(tip.x - dir * s * 0.02f, tip.y + s * 0.24f), col);
    };
    switch (ic) {
        case Ico::Play:
            dl->AddTriangleFilled(ImVec2(c.x - s * 0.42f, c.y - s * 0.62f), ImVec2(c.x - s * 0.42f, c.y + s * 0.62f), ImVec2(c.x + s * 0.64f, c.y), col);
            break;
        case Ico::Pause:
            dl->AddRectFilled(ImVec2(c.x - s * 0.5f, c.y - s * 0.58f), ImVec2(c.x - s * 0.14f, c.y + s * 0.58f), col, s * 0.1f);
            dl->AddRectFilled(ImVec2(c.x + s * 0.14f, c.y - s * 0.58f), ImVec2(c.x + s * 0.5f, c.y + s * 0.58f), col, s * 0.1f);
            break;
        case Ico::Next:
        case Ico::Prev: {
            float d = ic == Ico::Next ? 1.f : -1.f;
            dl->AddTriangleFilled(ImVec2(c.x - d * s * 0.55f, c.y - s * 0.55f), ImVec2(c.x - d * s * 0.55f, c.y + s * 0.55f), ImVec2(c.x + d * s * 0.32f, c.y), col);
            ImVec2 b0(c.x + d * s * 0.34f, c.y - s * 0.55f), b1(c.x + d * s * 0.56f, c.y + s * 0.55f);
            dl->AddRectFilled(ImVec2(std::min(b0.x, b1.x), b0.y), ImVec2(std::max(b0.x, b1.x), b1.y), col, s * 0.06f);
            break;
        }
        case Ico::Shuffle: {
            ImVec2 l0(c.x - s * 0.7f, c.y - s * 0.45f), l1(c.x - s * 0.7f, c.y + s * 0.45f);
            ImVec2 r0(c.x + s * 0.42f, c.y + s * 0.45f), r1(c.x + s * 0.42f, c.y - s * 0.45f);
            dl->AddBezierCubic(l0, ImVec2(c.x - s * 0.1f, l0.y), ImVec2(c.x - s * 0.1f, r0.y), r0, col, lw);
            dl->AddBezierCubic(l1, ImVec2(c.x - s * 0.1f, l1.y), ImVec2(c.x - s * 0.1f, r1.y), r1, col, lw);
            arrow(r0, 1.f); arrow(r1, 1.f);
            break;
        }
        case Ico::Repeat:
        case Ico::RepeatOne: {
            ImVec2 a(c.x - s * 0.68f, c.y - s * 0.42f), b(c.x + s * 0.68f, c.y + s * 0.42f);
            dl->AddRect(a, b, col, s * 0.32f, 0, lw);
            arrow(ImVec2(c.x + s * 0.12f, a.y), 1.f);
            arrow(ImVec2(c.x - s * 0.12f, b.y), -1.f);
            if (ic == Ico::RepeatOne) {
                float fs = s * 0.9f;
                ImVec2 ts = F.tiny->CalcTextSizeA(fs, FLT_MAX, 0, "1");
                dl->AddText(F.tiny, fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), col, "1");
            }
            break;
        }
        case Ico::Minimize: {   // card shrinking into the corner: frame + small filled box top-right
            dl->AddRect(ImVec2(c.x - s * 0.65f, c.y - s * 0.55f), ImVec2(c.x + s * 0.65f, c.y + s * 0.55f), col, s * 0.18f, 0, lw);
            dl->AddRectFilled(ImVec2(c.x + s * 0.02f, c.y - s * 0.4f), ImVec2(c.x + s * 0.5f, c.y - s * 0.02f), col, s * 0.08f);
            break;
        }
        case Ico::Expand: {     // two corner arrows pointing out
            float a = s * 0.62f, k = s * 0.3f;
            dl->AddLine(ImVec2(c.x + a, c.y - a), ImVec2(c.x + s * 0.12f, c.y - s * 0.12f), col, lw);
            dl->AddLine(ImVec2(c.x - a, c.y + a), ImVec2(c.x - s * 0.12f, c.y + s * 0.12f), col, lw);
            dl->AddLine(ImVec2(c.x + a - k, c.y - a), ImVec2(c.x + a, c.y - a), col, lw);
            dl->AddLine(ImVec2(c.x + a, c.y - a), ImVec2(c.x + a, c.y - a + k), col, lw);
            dl->AddLine(ImVec2(c.x - a + k, c.y + a), ImVec2(c.x - a, c.y + a), col, lw);
            dl->AddLine(ImVec2(c.x - a, c.y + a), ImVec2(c.x - a, c.y + a - k), col, lw);
            break;
        }
        case Ico::Close:
            dl->AddLine(ImVec2(c.x - s * 0.5f, c.y - s * 0.5f), ImVec2(c.x + s * 0.5f, c.y + s * 0.5f), col, lw);
            dl->AddLine(ImVec2(c.x + s * 0.5f, c.y - s * 0.5f), ImVec2(c.x - s * 0.5f, c.y + s * 0.5f), col, lw);
            break;
        case Ico::Chevron:      // list icon: three lines with a play mark
            for (int i = 0; i < 3; ++i) {
                float y = c.y - s * 0.45f + i * s * 0.45f;
                dl->AddLine(ImVec2(c.x - s * 0.65f, y), ImVec2(c.x + (i == 2 ? s * 0.05f : s * 0.65f), y), col, lw);
            }
            dl->AddTriangleFilled(ImVec2(c.x + s * 0.28f, c.y + s * 0.22f), ImVec2(c.x + s * 0.28f, c.y + s * 0.68f), ImVec2(c.x + s * 0.7f, c.y + s * 0.45f), col);
            break;
        case Ico::Note:
            dl->AddCircleFilled(ImVec2(c.x - s * 0.32f, c.y + s * 0.48f), s * 0.28f, col, 24);
            dl->AddLine(ImVec2(c.x - s * 0.06f, c.y + s * 0.48f), ImVec2(c.x - s * 0.06f, c.y - s * 0.62f), col, lw);
            dl->AddLine(ImVec2(c.x - s * 0.06f, c.y - s * 0.62f), ImVec2(c.x + s * 0.5f, c.y - s * 0.38f), col, lw);
            break;
    }
}

// Round icon button: hover halo, press sink. `primary` = big white disc (play/pause).
static bool IconBtn(const char* id, ImVec2 c, float r, Ico ic, bool enabled, bool active = false, bool primary = false) {
    ImGui::SetCursorScreenPos(ImVec2(c.x - r, c.y - r));
    bool clicked = ImGui::InvisibleButton(id, ImVec2(r * 2, r * 2)) && enabled;
    bool hov = enabled && ImGui::IsItemHovered(), held = enabled && ImGui::IsItemActive();
    float h = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f, 16.f), p = Approach(ImGui::GetItemID() + 1, held ? 1.f : 0.f, 24.f);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float rr = r * (1.f - 0.07f * p);
    if (primary) {
        dl->AddCircleFilled(c, rr + 5 * S * h, A(IM_COL32(255, 255, 255, (int)(36 * h))), 48);
        dl->AddCircleFilled(c, rr, A(enabled ? Mix(IM_COL32(234, 234, 234, 255), C_WHITE, h) : IM_COL32(60, 60, 60, 255)), 48);
        DrawIcon(dl, ic, ImVec2(c.x + (ic == Ico::Play ? r * 0.06f : 0.f), c.y), r * 0.42f, A(C_BLACK));
    } else {
        dl->AddCircleFilled(c, rr, A(IM_COL32(255, 255, 255, (int)(24 * h))), 40);
        ImU32 col = !enabled ? IM_COL32(70, 70, 70, 255) : active ? C_WHITE : Mix(IM_COL32(170, 170, 170, 255), C_WHITE, h);
        DrawIcon(dl, ic, c, r * 0.5f, A(col));
        if (active) dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.9f), 2.2f * S, A(C_WHITE), 12);
    }
    return clicked;
}

static std::string g_musicSel;          // source the user picked (empty = follow Windows)
static uint64_t g_artShown = 0, g_artPrev = 0;
static double g_artSwap = -10;
static bool g_seeking = false;
static float g_seekFrac = 0;
static int g_musicTab = 0;              // 0 up next, 1 playlists, 2 history

// Which player the panels control: the one the user picked, else what Windows calls current.
static const media::Session* PickSession(const media::Snapshot& ms) {
    const media::Session* cur = nullptr;
    for (auto& s : ms.sessions) if (s.key == g_musicSel) cur = &s;
    if (!cur) for (auto& s : ms.sessions) if (s.current) cur = &s;
    if (!cur) for (auto& s : ms.sessions) if (s.playing) cur = &s;
    if (!cur && !ms.sessions.empty()) cur = &ms.sessions[0];
    return cur;
}
static std::string g_lastCurId;         // queue item last scrolled to

// The browser tab to show: the one whose queue is playing the selected song, else the freshest.
static const browserlink::Tab* LinkTab(const browserlink::State& ls, const media::Session* cur) {
    const browserlink::Tab* best = nullptr;
    for (auto& t : ls.tabs) {
        if (cur) for (auto& q : t.queue) if (q.cur && !q.title.empty() && q.title == cur->title) return &t;
        bool better = !best || (t.queue.empty() == best->queue.empty() ? t.updated > best->updated : !t.queue.empty());
        if (better) best = &t;
    }
    return best;
}

static void ListMessage(float x, float y, float w, const char* title, const char* body) {
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    Text(F.semi, C_TEXT, "%s", title);
    ImGui::SetCursorScreenPos(ImVec2(x, y + 26 * S));
    ImGui::PushFont(F.body, F.body->LegacySize);
    Wrapped(C_DIM, body, x + w - ImGui::GetWindowPos().x);   // wrap position is window-local
    ImGui::PopFont();
}

// One list row: cover (or initial), two lines of text, optional right-hand text. Returns clicked.
static bool ListRow(const char* id, float w, ImTextureID tex, const std::string& initial, const std::string& l1,
                    const std::string& l2, const std::string& right, bool current, float appear) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = 48 * S, th = 38 * S;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f, 18.f);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * appear);
    if (current) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), A(IM_COL32(255, 255, 255, 26)), 10 * S);
    else if (hv > 0.01f) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), A(IM_COL32(255, 255, 255, (int)(14 * hv))), 10 * S);
    ImVec2 t0(p.x + 6 * S, p.y + (h - th) * 0.5f), t1(t0.x + th, t0.y + th);
    if (tex) dl->AddImageRounded(tex, t0, t1, ImVec2(0, 0), ImVec2(1, 1), A(C_WHITE), 7 * S);
    else {
        dl->AddRectFilledMultiColor(t0, t1, A(IM_COL32(60, 60, 64, 255)), A(IM_COL32(34, 34, 36, 255)), A(IM_COL32(18, 18, 20, 255)), A(IM_COL32(34, 34, 36, 255)));
        if (!initial.empty()) {
            ImVec2 is = MeasureRaw(F.semi, F.semi->LegacySize, initial.c_str());
            TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2((t0.x + t1.x - is.x) * 0.5f, (t0.y + t1.y - is.y) * 0.5f), C_TEXT, initial.c_str());
        } else DrawIcon(dl, Ico::Note, ImVec2((t0.x + t1.x) * 0.5f, (t0.y + t1.y) * 0.5f), th * 0.22f, A(C_FAINT));
    }
    if (current) {   // little live bars over the cover
        dl->AddRectFilled(t0, t1, A(IM_COL32(0, 0, 0, 120)), 7 * S);
        float tt = (float)ImGui::GetTime();
        for (int i = 0; i < 3; ++i) {
            float hh = (5 + 9 * (0.5f + 0.5f * std::sin(tt * (6.f + i * 1.9f) + i))) * S;
            float x = t0.x + th * 0.5f - 7 * S + i * 5.5f * S;
            dl->AddRectFilled(ImVec2(x, t0.y + th * 0.5f + 7 * S - hh), ImVec2(x + 3 * S, t0.y + th * 0.5f + 7 * S), A(C_WHITE), 1.2f * S);
        }
    } else if (hv > 0.01f) {   // play hint on hover
        dl->AddRectFilled(t0, t1, A(IM_COL32(0, 0, 0, (int)(110 * hv))), 7 * S);
        DrawIcon(dl, Ico::Play, ImVec2((t0.x + t1.x) * 0.5f + 1 * S, (t0.y + t1.y) * 0.5f), th * 0.22f, A(IM_COL32(255, 255, 255, (int)(255 * hv))));
    }
    float rw = right.empty() ? 0.f : MeasureRaw(F.tiny, F.tiny->LegacySize, right.c_str()).x + 14 * S;
    float tx = t1.x + 12 * S, tw = p.x + w - tx - rw - 8 * S;
    TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(tx, p.y + 6 * S), current ? C_WHITE : C_TEXT, Ellipsize(F.semi, F.semi->LegacySize, l1, tw).c_str());
    if (!l2.empty()) TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(tx, p.y + 27 * S), C_DIM, Ellipsize(F.tiny, F.tiny->LegacySize, l2, tw).c_str());
    if (!right.empty()) TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(p.x + w - rw, p.y + (h - 14 * S) * 0.5f), C_DIM, right.c_str());
    ImGui::PopStyleVar();
    return clicked;
}

static std::string Initial(const std::string& s) {
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char ch = (unsigned char)s[i];
        if (ch < 0x80) { if (isalnum(ch)) return std::string(1, (char)toupper(ch)); continue; }
        size_t n = ch >= 0xF0 ? 4 : ch >= 0xE0 ? 3 : 2;   // first non-ASCII character, whole
        return s.substr(i, n);
    }
    return "";
}

// Browser link lists under the player: Up next / Playlists / History.
static void LinkLists(const media::Snapshot& ms, const media::Session* cur, float rx, float rw, float by, float H) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    browserlink::State ls = browserlink::Get();
    const browserlink::Tab* tab = LinkTab(ls, cur);

    // status under the volume sliders (left column)
    {
        const float lx = 28 * S, ly = by + 120 * S;
        bool ok = tab != nullptr;
        float pulse = ok ? 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 3.f) : 0.f;
        dl->AddCircleFilled(ImVec2(lx + 4 * S, ly + 8 * S), (4 + 3 * pulse) * S, A(IM_COL32(255, 255, 255, (int)(40 * pulse))), 16);
        dl->AddCircleFilled(ImVec2(lx + 4 * S, ly + 8 * S), 4 * S, A(ok ? C_WHITE : C_FAINT), 16);
        std::string browser = ok ? tab->browser : "";
        if (ok && cur) for (auto& q : tab->queue) if (q.cur && q.title == cur->title) browser = cur->app;   // Windows knows "Opera GX"
        std::string st = ok ? "YouTube Music · " + browser : ls.connections ? "Extension connected" : "Browser not linked";
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(lx + 16 * S, ly), ok ? C_TEXT : C_DIM, st.c_str());
        const char* sub = ok ? "Queue and playlists come from your open tab." : ls.connections ? "Open music.youtube.com in the browser." :
                               "Set it up in Noirstrap: Overlay > Music panel.";
        ImGui::SetCursorScreenPos(ImVec2(lx, ly + 20 * S));
        ImGui::PushFont(F.tiny, F.tiny->LegacySize);
        Wrapped(C_FAINT, sub, lx + 228 * S);
        ImGui::PopFont();
    }

    ImGui::SetCursorScreenPos(ImVec2(rx, by));
    { const char* l[] = { "Up next", "Playlists", "History" }; const int v[] = { 0, 1, 2 }; Segmented("mtab", &g_musicTab, l, v, 3); }
    const float ly = by + 56 * S, lh = H - ly - 18 * S;

    ImGui::SetCursorScreenPos(ImVec2(rx - 4 * S, ly));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2 * S));
    ImGui::BeginChild("##mlist", ImVec2(rw + 8 * S, lh), 0, ImGuiWindowFlags_NoBackground);
    const float w = ImGui::GetContentRegionAvail().x;
    float x0 = ImGui::GetCursorScreenPos().x;
    float listT = Since(g_animT0);

    if (g_musicTab == 2) {
        if (ms.history.empty()) ListMessage(x0, ImGui::GetCursorScreenPos().y + 6 * S, w, "Nothing yet", "Songs you play while Noirstrap is running show up here.");
        for (int i = 0; i < (int)ms.history.size(); ++i) {
            const auto& hh = ms.history[i];
            ImGui::PushID(i);
            ListRow("h", w, ArtTex(hh.art, false), "", hh.title, hh.artist.empty() ? hh.app : hh.artist + "  ·  " + hh.app, "",
                    i == 0 && cur && cur->playing && cur->title == hh.title, EaseOut((listT - i * 0.03f) / 0.3f));
            ImGui::PopID();
        }
    } else if (!ls.listening) {
        ListMessage(x0, ImGui::GetCursorScreenPos().y + 6 * S, w, "Link unavailable", "Noirstrap couldn't open its local port (47821-47823). Another program may be using it.");
    } else if (!tab) {
        ListMessage(x0, ImGui::GetCursorScreenPos().y + 6 * S, w, ls.connections ? "Open YouTube Music" : "Browser not linked",
                    ls.connections ? "The extension is connected. Open music.youtube.com in that browser and your queue and playlists appear here."
                                   : "Install the Noirstrap Music Link extension from Noirstrap > Overlay > Music panel, then open music.youtube.com.");
    } else if (g_musicTab == 0) {
        if (tab->queue.empty())
            ListMessage(x0, ImGui::GetCursorScreenPos().y + 6 * S, w, "Queue is empty", "Play something in YouTube Music, or pick one of your playlists.");
        // keep the playing song in view when it changes
        std::string curId; int curRow = -1;
        for (int i = 0; i < (int)tab->queue.size(); ++i) if (tab->queue[i].cur) { curId = tab->queue[i].id + tab->queue[i].title; curRow = i; }
        if (curRow >= 0 && (curId != g_lastCurId || listT < 0.05f)) {
            g_lastCurId = curId;
            ImGui::SetScrollY(std::max(0.f, curRow * 50 * S - 50 * S));
        }
        for (int i = 0; i < (int)tab->queue.size(); ++i) {
            const auto& q = tab->queue[i];
            ImGui::PushID(i);
            ImTextureID tx = ArtTex(media::UrlArtKey(q.thumb), false);
            if (ListRow("q", w, tx, "", q.title, q.artist, q.dur, q.cur, EaseOut((listT - std::min(i, 12) * 0.03f) / 0.3f)) && !q.cur) {
                browserlink::PlayQueue(tab->key, q.index, q.id);
                Toast("Playing " + q.title);
            }
            ImGui::PopID();
        }
    } else {
        if (tab->playlists.empty())
            ListMessage(x0, ImGui::GetCursorScreenPos().y + 6 * S, w, "No playlists found",
                        "Noirstrap reads them from YouTube Music's left sidebar. Make sure you're signed in there and the sidebar has loaded.");
        for (int i = 0; i < (int)tab->playlists.size(); ++i) {
            const auto& p = tab->playlists[i];
            ImGui::PushID(i);
            if (ListRow("p", w, 0, Initial(p.title), p.title, p.sub, "", false, EaseOut((listT - std::min(i, 12) * 0.03f) / 0.3f))) {
                browserlink::PlayPlaylist(tab->key, p.id);
                Toast("Playing " + p.title);
                g_musicTab = 0;   // jump to its queue
            }
            ImGui::PopID();
        }
    }
    ImGui::Dummy(ImVec2(0, 8 * S));
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void DrawMusic() {
    ImGuiIO& io = ImGui::GetIO();
    // Old cover textures go away between frames, never while this frame still uses them
    if (g_tex.size() > 300) { for (auto& [k, srv] : g_tex) if (srv) srv->Release(); g_tex.clear(); }

    RootBegin("##music");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    const float t = EaseOut(Since(g_animT0) / 0.35f);
    const double now = media::Now();
    media::Snapshot ms = media::Get();
    int musicKey;
    bool linkOn;
    { std::lock_guard lk(config::Mutex()); musicKey = config::Get().musicKey; linkOn = config::Get().musicLink; }

    const media::Session* cur = PickSession(ms);

    uint64_t art = cur ? cur->art : 0;
    if (art != g_artShown) { g_artPrev = g_artShown; g_artShown = art; g_artSwap = ImGui::GetTime(); }
    float xf = EaseOut(Since(g_artSwap) / 0.5f);

    // ---- ambient: the cover, blurred, washes the background; then darkened for contrast
    auto ambient = [&](uint64_t k, float al) {
        if (al <= 0.01f) return;
        if (ImTextureID tx = ArtTex(k, true))
            bg->AddImage(tx, ImVec2(-W * 0.15f, -H * 0.9f), ImVec2(W * 1.15f, H * 1.9f), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, (int)(255 * al)));
    };
    ambient(g_artPrev, 0.55f * (1 - xf) * t);
    ambient(g_artShown, 0.55f * xf * t);
    bg->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 110), IM_COL32(0, 0, 0, 140), IM_COL32(0, 0, 0, 215), IM_COL32(0, 0, 0, 200));
    dl->AddRect(ImVec2(0, 0), io.DisplaySize, IM_COL32(255, 255, 255, 40));

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
    const float pad = 28 * S;

    // ---- header (drag handle)
    Logo(dl, ImVec2(pad + 13 * S, 29 * S), 26 * S, t, 0.f);
    const float hfs = F.semi->LegacySize * 1.08f;
    TextAt(dl, F.semi, hfs, ImVec2(pad + 36 * S, 18 * S), C_TEXT, "Now Playing");
    {
        float nw = Measure(F.semi, hfs, "Now Playing").x;
        const char* ex = "EXPERIMENTAL";
        float efs = F.tiny->LegacySize * 0.82f;
        ImVec2 es = Measure(F.tiny, efs, ex);
        ImVec2 pa(pad + 36 * S + nw + 10 * S, 21 * S);
        dl->AddRect(pa, ImVec2(pa.x + es.x + 14 * S, pa.y + es.y + 6 * S), A(IM_COL32(255, 255, 255, 60)), 6 * S);
        TextAt(dl, F.tiny, efs, ImVec2(pa.x + 7 * S, pa.y + 3 * S), C_DIM, ex);
        char hint[64]; snprintf(hint, sizeof hint, T("%s or Esc to close"), hotkeys::MusicComboName(musicKey));
        ImVec2 hs = Measure(F.tiny, F.tiny->LegacySize, hint);
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(W - 100 * S - hs.x, 21 * S), IM_COL32(125, 125, 125, 255), hint);
    }
    // minimize: the card that stays over the game
    if (IconBtn("##min", ImVec2(W - 70 * S, 19 * S), 13 * S, Ico::Minimize, true)) app::RequestMusic(app::kMusicMinimize);
    dl->AddLine(ImVec2(pad, 56 * S), ImVec2(W - pad, 56 * S), A(C_LINE));

    // ---- cover
    const float top = 76 * S, artSz = 228 * S, rnd = 16 * S;
    ImVec2 a0(pad, top), a1(pad + artSz, top + artSz);
    for (int i = 1; i <= 7; ++i)
        dl->AddRectFilled(ImVec2(a0.x - i * 2 * S, a0.y + i * 1.5f * S), ImVec2(a1.x + i * 2 * S, a1.y + i * 3 * S), A(IM_COL32(0, 0, 0, 16)), rnd + i * 2 * S);
    dl->AddRectFilled(a0, a1, A(IM_COL32(24, 24, 26, 255)), rnd);
    bool anyArt = false;
    auto cover = [&](uint64_t k, float al) {
        if (al <= 0.01f) return;
        if (ImTextureID tx = ArtTex(k, false)) {
            dl->AddImageRounded(tx, a0, a1, ImVec2(0, 0), ImVec2(1, 1), A(IM_COL32(255, 255, 255, (int)(255 * al))), rnd);
            anyArt = true;
        }
    };
    cover(g_artPrev, 1 - xf);
    cover(g_artShown, xf);
    if (!anyArt) DrawIcon(dl, Ico::Note, ImVec2((a0.x + a1.x) * 0.5f, (a0.y + a1.y) * 0.5f), artSz * 0.17f, A(IM_COL32(80, 80, 82, 255)));
    dl->AddRect(a0, a1, A(IM_COL32(255, 255, 255, 30)), rnd);

    // live level bars on the cover, driven by the app's real audio peak
    if (cur && cur->playing) {
        float lvl = Approach(ImGui::GetID("lvl"), std::sqrt(Clamp01(cur->peak)), 18.f);
        ImVec2 pb(a1.x - 50 * S, a1.y - 34 * S), pe(a1.x - 12 * S, a1.y - 12 * S);
        dl->AddRectFilled(pb, pe, A(IM_COL32(0, 0, 0, 150)), 7 * S);
        float tt = (float)ImGui::GetTime();
        for (int i = 0; i < 4; ++i) {
            float wob = 0.55f + 0.45f * std::sin(tt * (7.f + i * 2.3f) + i * 1.7f);
            float hh = (3 + 12 * Clamp01(lvl * (0.6f + 0.6f * wob))) * S;
            float x = pb.x + 8 * S + i * 6.5f * S;
            dl->AddRectFilled(ImVec2(x, pe.y - 5 * S - hh), ImVec2(x + 3.5f * S, pe.y - 5 * S), A(C_WHITE), 1.5f * S);
        }
    }

    // ---- right column
    const float rx = a1.x + 32 * S, rw = W - pad - rx;
    float y = top;

    // sources: one chip per app that's publishing media
    {
        float x = rx;
        for (int i = 0; i < (int)ms.sessions.size(); ++i) {
            const auto& s = ms.sessions[i];
            ImVec2 ts = MeasureRaw(F.tiny, F.tiny->LegacySize, s.app.c_str());
            float cw = ts.x + (s.playing ? 34 : 24) * S, ch = 26 * S;
            if (x + cw > rx + rw) break;
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            ImGui::PushID(i);
            bool clicked = ImGui::InvisibleButton("src", ImVec2(cw, ch));
            bool hov = ImGui::IsItemHovered();
            float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
            ImGui::PopID();
            if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (clicked) g_musicSel = s.key;
            bool sel = &s == cur;
            dl->AddRectFilled(ImVec2(x, y), ImVec2(x + cw, y + ch), A(sel ? C_WHITE : Mix(IM_COL32(255, 255, 255, 16), IM_COL32(255, 255, 255, 36), hv)), ch * 0.5f);
            float tx = x + 12 * S;
            if (s.playing) {
                float pulse = 0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 4.f);
                dl->AddCircleFilled(ImVec2(x + 14 * S, y + ch * 0.5f), (2.5f + pulse) * S, A(sel ? C_BLACK : C_WHITE), 12);
                tx += 10 * S;
            }
            TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(tx, y + (ch - ts.y) * 0.5f), sel ? C_BLACK : Mix(C_DIM, C_TEXT, hv), s.app.c_str());
            x += cw + 6 * S;
        }
    }
    y += 42 * S;

    if (!cur) {
        TextAt(dl, F.title, F.title->LegacySize * 0.9f, ImVec2(rx, y), C_TEXT, "Nothing playing");
        ImGui::SetCursorScreenPos(ImVec2(rx, y + 44 * S));
        ImGui::PushFont(F.body, F.body->LegacySize);
        Wrapped(C_DIM, ms.available
            ? "Start a song in Spotify, YouTube Music (in any browser) or any player that shows up in the Windows volume flyout. It appears here right away."
            : "Windows' media controls aren't available on this PC, so Noirstrap can't see what's playing.", rx + rw);
        ImGui::PopFont();
    } else {
        // title (scrolls when it doesn't fit)
        std::string title = cur->title.empty() ? std::string(T("Unknown title")) : cur->title;
        float tfs = F.title->LegacySize * 0.92f;
        ImVec2 ts = MeasureRaw(F.title, tfs, title.c_str());
        dl->PushClipRect(ImVec2(rx, y - 4 * S), ImVec2(rx + rw, y + ts.y + 4 * S), true);
        if (ts.x <= rw) TextAtRaw(dl, F.title, tfs, ImVec2(rx, y), C_TEXT, title.c_str());
        else {
            float gap = 56 * S, cyc = ts.x + gap, speed = 38 * S, hold = 2.2f;
            float period = hold + cyc / speed;
            float ph = (float)fmod(ImGui::GetTime(), (double)period);
            float off = ph < hold ? 0.f : (ph - hold) * speed;
            TextAtRaw(dl, F.title, tfs, ImVec2(rx - off, y), C_TEXT, title.c_str());
            TextAtRaw(dl, F.title, tfs, ImVec2(rx - off + cyc, y), C_TEXT, title.c_str());
        }
        dl->PopClipRect();
        y += ts.y + 4 * S;
        std::string artist = Ellipsize(F.semi, F.semi->LegacySize * 1.05f, cur->artist.empty() ? cur->app : cur->artist, rw);
        TextAtRaw(dl, F.semi, F.semi->LegacySize * 1.05f, ImVec2(rx, y), IM_COL32(215, 215, 215, 255), artist.c_str());
        y += 24 * S;
        if (!cur->album.empty()) {
            std::string album = Ellipsize(F.body, F.body->LegacySize, cur->album, rw);
            TextAtRaw(dl, F.body, F.body->LegacySize, ImVec2(rx, y), C_DIM, album.c_str());
        }

        // ---- timeline
        const float ty = top + 152 * S;
        double dur = cur->dur, pos = cur->Position(now);
        bool canSeek = cur->canSeek && dur > 0;
        ImGui::SetCursorScreenPos(ImVec2(rx, ty - 9 * S));
        ImGui::InvisibleButton("##seek", ImVec2(rw, 18 * S));
        ImGuiID sid = ImGui::GetItemID();
        bool hov = canSeek && ImGui::IsItemHovered(), act = canSeek && ImGui::IsItemActive();
        if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        float frac = dur > 0 ? (float)(pos / dur) : 0.f;
        if (act) { g_seekFrac = Clamp01((io.MousePos.x - rx) / rw); g_seeking = true; frac = g_seekFrac; }
        else if (g_seeking) {   // released: jump there
            g_seeking = false;
            frac = g_seekFrac;
            media::Send(cur->key, media::Cmd::Seek, g_seekFrac * dur);
        }
        float shown = act ? frac : Approach(sid, Clamp01(frac), 22.f);
        float grow = Approach(sid + 7, (hov || act) ? 1.f : 0.f, 16.f);
        float th = (4.f + 3.f * grow) * S;
        dl->AddRectFilled(ImVec2(rx, ty - th * 0.5f), ImVec2(rx + rw, ty + th * 0.5f), A(IM_COL32(255, 255, 255, 38)), th);
        if (dur > 0) {
            float hx = rx + rw * shown;
            dl->AddRectFilled(ImVec2(rx, ty - th * 0.5f), ImVec2(hx, ty + th * 0.5f), A(C_WHITE), th);
            dl->AddCircleFilled(ImVec2(hx, ty), (3.f + 4.f * grow) * S, A(C_WHITE), 24);
            if (hov && !act) {   // where a click would jump to
                float mf = Clamp01((io.MousePos.x - rx) / rw);
                std::string at = Clock(mf * dur);
                ImVec2 as = MeasureRaw(F.tiny, F.tiny->LegacySize, at.c_str());
                float mx = std::clamp(io.MousePos.x - as.x * 0.5f, rx, rx + rw - as.x);
                TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(mx, ty - 26 * S), C_TEXT, at.c_str());
            }
            std::string el = Clock(shown * dur), rem = "-" + Clock(dur - shown * dur);
            TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(rx, ty + 11 * S), C_DIM, el.c_str());
            ImVec2 rs = MeasureRaw(F.tiny, F.tiny->LegacySize, rem.c_str());
            TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(rx + rw - rs.x, ty + 11 * S), C_DIM, rem.c_str());
        } else TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(rx, ty + 11 * S), C_FAINT, cur->playing ? "Live" : "No timeline from this app");

        // ---- transport
        const float cy = ty + 64 * S, cx = rx + rw * 0.5f;
        if (IconBtn("##shuf", ImVec2(cx - 148 * S, cy), 18 * S, Ico::Shuffle, cur->canShuffle, cur->shuffle))
            media::Send(cur->key, media::Cmd::Shuffle, cur->shuffle ? 0 : 1);
        if (IconBtn("##prev", ImVec2(cx - 78 * S, cy), 23 * S, Ico::Prev, cur->canPrev)) media::Send(cur->key, media::Cmd::Prev);
        if (IconBtn("##play", ImVec2(cx, cy), 30 * S, cur->playing ? Ico::Pause : Ico::Play, cur->canPlayPause, false, true))
            media::Send(cur->key, media::Cmd::PlayPause);
        if (IconBtn("##next", ImVec2(cx + 78 * S, cy), 23 * S, Ico::Next, cur->canNext)) media::Send(cur->key, media::Cmd::Next);
        if (IconBtn("##rep", ImVec2(cx + 148 * S, cy), 18 * S, cur->repeat == 1 ? Ico::RepeatOne : Ico::Repeat, cur->canRepeat, cur->repeat != 0))
            media::Send(cur->key, media::Cmd::Repeat, (cur->repeat + 1) % 3);

        // keyboard: Space play/pause, arrows skip 10 s
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && cur->canPlayPause) media::Send(cur->key, media::Cmd::PlayPause);
        if (canSeek && ImGui::IsKeyPressed(ImGuiKey_RightArrow)) media::Send(cur->key, media::Cmd::Seek, std::min(dur, pos + 10));
        if (canSeek && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) media::Send(cur->key, media::Cmd::Seek, std::max(0.0, pos - 10));
    }

    // ---- bottom: volumes (left) and this session's history (right)
    const float by = top + artSz + 26 * S;
    auto volRow = [&](const char* id, const char* label, float vol, float peak, const std::string& key, media::Cmd cmd, float yy) {
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(pad, yy), C_DIM, label);
        if (vol < 0) {
            ImVec2 ls = Measure(F.tiny, F.tiny->LegacySize, label);
            TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(pad + ls.x + 8 * S, yy), C_FAINT, "no sound yet");
            return;
        }
        ImGui::PushID(id);
        ImGui::SetCursorScreenPos(ImVec2(pad - 12 * S, yy + 16 * S));
        ImGui::SetNextItemWidth(artSz + 12 * S);
        int v = (int)std::lround(vol * 100);
        if (SliderCore(true, &v, 0, 100, "%d%%")) media::Send(key, cmd, v / 100.0);
        ImGui::PopID();
    };
    if (cur) volRow("##vapp", Fmt1("%s volume", cur->app).c_str(), cur->volume, cur->peak, cur->key, media::Cmd::Volume, by);
    volRow("##vrbx", "Roblox volume", ms.robloxVolume, ms.robloxPeak, "", media::Cmd::RobloxVolume, by + (!cur ? 0 : cur->volume >= 0 ? 54 * S : 26 * S));

    if (linkOn) LinkLists(ms, cur, rx, rw, by, H);
    else {
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(rx, by + 6 * S), C_DIM, "PLAYED THIS SESSION");
        float tile = 54 * S, step = 84 * S, x = rx, yy = by + 28 * S;
        if (ms.history.empty())
            TextAt(dl, F.body, F.body->LegacySize, ImVec2(rx, yy + 4 * S), C_FAINT, "Songs you play show up here.");
        for (int i = 0; i < (int)ms.history.size() && x + tile <= rx + rw; ++i, x += step) {
            const auto& h = ms.history[i];
            float it = EaseOut((Since(g_animT0) - 0.1f - i * 0.04f) / 0.35f);
            ImVec2 p0(x, yy + (1 - it) * 10 * S), p1(x + tile, p0.y + tile);
            ImGui::SetCursorScreenPos(p0);
            ImGui::PushID(1000 + i);
            ImGui::InvisibleButton("h", ImVec2(step - 8 * S, tile + 22 * S));
            bool hov = ImGui::IsItemHovered();
            ImGui::PopID();
            float hv = Approach(ImGui::GetID(h.title.c_str()), hov ? 1.f : 0.f);
            ImU32 tint = IM_COL32(255, 255, 255, (int)(255 * it * (0.75f + 0.25f * hv)));
            if (ImTextureID tx = ArtTex(h.art, false)) dl->AddImageRounded(tx, p0, p1, ImVec2(0, 0), ImVec2(1, 1), A(tint), 9 * S);
            else {
                dl->AddRectFilled(p0, p1, A(IM_COL32(28, 28, 30, (int)(255 * it))), 9 * S);
                DrawIcon(dl, Ico::Note, ImVec2((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f), tile * 0.18f, A(C_FAINT));
            }
            if (i == 0 && cur && cur->playing && cur->title == h.title) dl->AddRect(p0, p1, A(IM_COL32(255, 255, 255, 160)), 9 * S, 0, 1.5f * S);
            std::string nm = Ellipsize(F.tiny, F.tiny->LegacySize * 0.95f, h.title, step - 12 * S);
            TextAtRaw(dl, F.tiny, F.tiny->LegacySize * 0.95f, ImVec2(x, p1.y + 5 * S), Mix(C_DIM, C_TEXT, hv), nm.c_str());
            if (hov) {
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * S, 8 * S));
                ImGui::BeginTooltip();
                Text(F.semi, C_TEXT, "%s", h.title.c_str());
                Text(F.tiny, C_DIM, "%s%s%s", h.artist.c_str(), h.artist.empty() ? "" : "  ·  ", h.app.c_str());
                ImGui::EndTooltip();
                ImGui::PopStyleVar();
            }
        }
    }

    ImGui::PopStyleVar();
    TitleButtons(W, false);
    DrawToast(0);
    ImGui::End();
}

// ------------------------------------------------------------------ minimized music player
static double g_miniT0 = 0;
static int g_miniTab = 0;               // drawer: 0 up next, 1 playlists
static bool g_mSeeking = false;
static float g_mSeekFrac = 0;
static std::string g_miniLastCur;

static void MiniDrawerRows(const browserlink::Tab& tab, float w, float listT) {
    if (g_miniTab == 0) {
        if (tab.queue.empty()) ListMessage(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + 4 * S, w, "Queue is empty", "Pick one of your playlists.");
        int curRow = -1; std::string curId;
        for (int i = 0; i < (int)tab.queue.size(); ++i) if (tab.queue[i].cur) { curRow = i; curId = tab.queue[i].id + tab.queue[i].title; }
        if (curRow >= 0 && (curId != g_miniLastCur || listT < 0.05f)) { g_miniLastCur = curId; ImGui::SetScrollY(std::max(0.f, (curRow - 1) * 50 * S)); }
        for (int i = 0; i < (int)tab.queue.size(); ++i) {
            const auto& q = tab.queue[i];
            ImGui::PushID(i);
            if (ListRow("q", w, ArtTex(media::UrlArtKey(q.thumb), false), "", q.title, q.artist, q.dur, q.cur, EaseOut((listT - std::min(i, 8) * 0.03f) / 0.25f)) && !q.cur)
                browserlink::PlayQueue(tab.key, q.index, q.id);
            ImGui::PopID();
        }
    } else {
        if (tab.playlists.empty())
            ListMessage(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + 4 * S, w, "No playlists found", "Sign in to YouTube Music and let its sidebar load.");
        for (int i = 0; i < (int)tab.playlists.size(); ++i) {
            const auto& p = tab.playlists[i];
            ImGui::PushID(i);
            if (ListRow("p", w, 0, Initial(p.title), p.title, p.sub, "", false, EaseOut((listT - std::min(i, 8) * 0.03f) / 0.25f))) {
                browserlink::PlayPlaylist(tab.key, p.id);
                g_miniTab = 0;
            }
            ImGui::PopID();
        }
    }
}

void DrawMini(const MiniLayout& L) {
    ImGuiIO& io = ImGui::GetIO();
    if (L.justOpened) g_miniT0 = ImGui::GetTime();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##mini", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float t = EaseOut((float)(ImGui::GetTime() - g_miniT0) / 0.3f);
    const double now = media::Now();
    media::Snapshot ms = media::Get();
    const media::Session* cur = PickSession(ms);
    bool linkOn;
    { std::lock_guard lk(config::Mutex()); linkOn = config::Get().musicLink; }

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);

    // ---- card
    const ImVec2 a(L.card.x, L.card.y + (1 - t) * -8 * S), b(a.x + L.cardSize.x, a.y + L.cardSize.y);
    const float r = 16 * S;
    for (int i = 1; i <= 5; ++i)
        dl->AddRectFilled(ImVec2(a.x - i * 1.5f * S, a.y - i * 0.5f * S + 3 * S), ImVec2(b.x + i * 1.5f * S, b.y + i * 2.2f * S), A(IM_COL32(0, 0, 0, 16)), r + i * 2 * S);
    dl->AddRectFilled(a, b, A(IM_COL32(12, 12, 13, 240)), r);
    if (cur && cur->art)
        if (ImTextureID bt = ArtTex(cur->art, true))   // a wash of the cover's colours
            dl->AddImageRounded(bt, a, b, ImVec2(0.1f, 0.1f), ImVec2(0.9f, 0.9f), A(IM_COL32(255, 255, 255, 80)), r);
    dl->AddRectFilled(a, b, A(IM_COL32(0, 0, 0, 70)), r);
    dl->AddRect(a, b, A(IM_COL32(255, 255, 255, 36)), r);

    const float as = L.cardSize.y - 32 * S;
    const ImVec2 p0(a.x + 16 * S, a.y + 16 * S), p1(p0.x + as, p0.y + as);
    // the cover is a button: click to open/close the song drawer (Up next / Playlists). Hover: soft glow + list mark.
    ImGui::SetCursorScreenPos(p0);
    bool coverClicked = ImGui::InvisibleButton("##mcover", ImVec2(as, as));
    bool coverHov = ImGui::IsItemHovered();
    float ch = Approach(ImGui::GetItemID(), coverHov ? 1.f : 0.f, 14.f);
    float press = Approach(ImGui::GetItemID() + 1, ImGui::IsItemActive() ? 1.f : 0.f, 24.f);
    if (coverHov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (coverClicked) mini::ToggleDrawer();
    if (ch > 0.01f) {
        float pulse = 0.85f + 0.15f * std::sin((float)ImGui::GetTime() * 4.f);
        for (int i = 1; i <= 6; ++i) {
            float g = i * 1.8f * S;
            dl->AddRectFilled(ImVec2(p0.x - g, p0.y - g), ImVec2(p1.x + g, p1.y + g), A(IM_COL32(255, 255, 255, (int)(11 * ch * pulse))), 11 * S + g);
        }
    }
    if (ImTextureID tx = cur ? ArtTex(cur->art, false) : 0) {
        float k = (2.f * ch - 2.5f * press) * S;   // grows a touch on hover, sinks on press
        dl->AddImageRounded(tx, ImVec2(p0.x - k, p0.y - k), ImVec2(p1.x + k, p1.y + k), ImVec2(0, 0), ImVec2(1, 1), A(C_WHITE), 11 * S);
    }
    else {
        dl->AddRectFilled(p0, p1, A(IM_COL32(28, 28, 30, 255)), 11 * S);
        DrawIcon(dl, Ico::Note, ImVec2((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f), as * 0.18f, A(C_FAINT));
    }
    dl->AddRect(p0, p1, A(IM_COL32(255, 255, 255, 30)), 11 * S);
    if (cur && cur->playing) {   // level bars on the cover
        float lvl = Approach(ImGui::GetID("mlvl"), std::sqrt(Clamp01(cur->peak)), 18.f);
        ImVec2 q0(p1.x - 34 * S, p1.y - 24 * S), q1(p1.x - 6 * S, p1.y - 6 * S);
        dl->AddRectFilled(q0, q1, A(IM_COL32(0, 0, 0, 150)), 6 * S);
        float tt = (float)ImGui::GetTime();
        for (int i = 0; i < 4; ++i) {
            float wob = 0.55f + 0.45f * std::sin(tt * (7.f + i * 2.3f) + i * 1.7f);
            float hh = (2 + 9 * Clamp01(lvl * (0.6f + 0.6f * wob))) * S;
            float x = q0.x + 5 * S + i * 5 * S;
            dl->AddRectFilled(ImVec2(x, q1.y - 4 * S - hh), ImVec2(x + 2.6f * S, q1.y - 4 * S), A(C_WHITE), 1.2f * S);
        }
    }

    if (ch > 0.01f) {   // hover: dim the cover a little and show the list mark in the middle
        dl->AddRectFilled(p0, p1, A(IM_COL32(0, 0, 0, (int)(110 * ch))), 11 * S);
        dl->AddRect(ImVec2(p0.x - 1, p0.y - 1), ImVec2(p1.x + 1, p1.y + 1), A(IM_COL32(255, 255, 255, (int)(170 * ch))), 12 * S, 0, 1.5f * S);
        ImVec2 cc((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        dl->AddCircleFilled(cc, 17 * S * (0.8f + 0.2f * ch), A(IM_COL32(255, 255, 255, (int)(235 * ch))), 32);
        DrawIcon(dl, Ico::Chevron, cc, 8 * S, A(IM_COL32(0, 0, 0, (int)(255 * ch))));
    }
    const float tx = p1.x + 14 * S, tr = b.x - 14 * S, tw = tr - tx;
    // top-right: song list drawer, expand, close
    const float iy = a.y + 22 * S;
    if (IconBtn("##mclose", ImVec2(tr - 9 * S, iy), 12 * S, Ico::Close, true)) app::RequestMusic(app::kMusicCloseMini);
    if (IconBtn("##mexp", ImVec2(tr - 37 * S, iy), 12 * S, Ico::Expand, true)) app::RequestMusic(app::kMusicExpand);
    if (IconBtn("##mlist", ImVec2(tr - 65 * S, iy), 12 * S, Ico::Chevron, true, mini::DrawerOpen())) mini::ToggleDrawer();

    if (!cur) {
        TextAt(dl, F.semi, F.semi->LegacySize, ImVec2(tx, a.y + 14 * S), C_TEXT, "Nothing playing");
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(tx, a.y + 38 * S), C_DIM, Ellipsize(F.tiny, F.tiny->LegacySize, T("Start a song in your player"), tw).c_str());
    } else {
        std::string title = Ellipsize(F.semi, F.semi->LegacySize, cur->title.empty() ? std::string(T("Unknown title")) : cur->title, tw - 82 * S);
        TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(tx, a.y + 13 * S), C_TEXT, title.c_str());
        std::string who = Ellipsize(F.tiny, F.tiny->LegacySize, cur->artist.empty() ? cur->app : cur->artist, tw);
        TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(tx, a.y + 37 * S), IM_COL32(190, 190, 190, 255), who.c_str());

        // timeline (click or drag to seek)
        const float by = a.y + 66 * S;
        double dur = cur->dur, pos = cur->Position(now);
        bool canSeek = cur->canSeek && dur > 0;
        ImGui::SetCursorScreenPos(ImVec2(tx, by - 7 * S));
        ImGui::InvisibleButton("##mseek", ImVec2(tw, 14 * S));
        ImGuiID sid = ImGui::GetItemID();
        bool hov = canSeek && ImGui::IsItemHovered(), act = canSeek && ImGui::IsItemActive();
        if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        float frac = dur > 0 ? (float)(pos / dur) : 0.f;
        if (act) { g_mSeekFrac = Clamp01((io.MousePos.x - tx) / tw); g_mSeeking = true; frac = g_mSeekFrac; }
        else if (g_mSeeking) { g_mSeeking = false; frac = g_mSeekFrac; media::Send(cur->key, media::Cmd::Seek, g_mSeekFrac * dur); }
        float shown = act ? frac : Approach(sid, Clamp01(frac), 22.f);
        float grow = Approach(sid + 7, (hov || act) ? 1.f : 0.f, 16.f);
        float th = (3.f + 2.f * grow) * S;
        dl->AddRectFilled(ImVec2(tx, by - th * 0.5f), ImVec2(tr, by + th * 0.5f), A(IM_COL32(255, 255, 255, 40)), th);
        if (dur > 0) {
            dl->AddRectFilled(ImVec2(tx, by - th * 0.5f), ImVec2(tx + tw * shown, by + th * 0.5f), A(C_WHITE), th);
            if (grow > 0.01f) dl->AddCircleFilled(ImVec2(tx + tw * shown, by), (2.f + 3.f * grow) * S, A(C_WHITE), 16);
            float tfs = F.tiny->LegacySize * 0.92f;
            std::string el = Clock(shown * dur), rem = "-" + Clock(dur - shown * dur);
            TextAtRaw(dl, F.tiny, tfs, ImVec2(tx, by + 6 * S), C_DIM, el.c_str());
            TextAtRaw(dl, F.tiny, tfs, ImVec2(tr - MeasureRaw(F.tiny, tfs, rem.c_str()).x, by + 6 * S), C_DIM, rem.c_str());
        }

        // transport
        const float cy = b.y - 25 * S, cx = tx + tw * 0.5f;
        if (IconBtn("##mprev", ImVec2(cx - 46 * S, cy), 14 * S, Ico::Prev, cur->canPrev)) media::Send(cur->key, media::Cmd::Prev);
        if (IconBtn("##mplay", ImVec2(cx, cy), 18 * S, cur->playing ? Ico::Pause : Ico::Play, cur->canPlayPause, false, true))
            media::Send(cur->key, media::Cmd::PlayPause);
        if (IconBtn("##mnext", ImVec2(cx + 46 * S, cy), 14 * S, Ico::Next, cur->canNext)) media::Send(cur->key, media::Cmd::Next);
    }

    // ---- drawer: Up next / Playlists, unfolding away from the screen edge
    if (L.drawerT > 0.001f) {
        float e = EaseOut(L.drawerT);
        float off = (1 - e) * 26 * S * (L.drawerLeft ? 1.f : -1.f);
        ImVec2 d0(L.drawer.x + off, L.drawer.y), d1(d0.x + L.drawerSize.x, d0.y + L.drawerSize.y);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t * e);
        for (int i = 1; i <= 5; ++i)
            dl->AddRectFilled(ImVec2(d0.x - i * 1.5f * S, d0.y + 3 * S), ImVec2(d1.x + i * 1.5f * S, d1.y + i * 2.2f * S), A(IM_COL32(0, 0, 0, 16)), r + i * 2 * S);
        dl->AddRectFilled(d0, d1, A(IM_COL32(12, 12, 13, 244)), r);
        dl->AddRect(d0, d1, A(IM_COL32(255, 255, 255, 36)), r);

        ImGui::SetCursorScreenPos(ImVec2(d0.x + 12 * S, d0.y + 12 * S));
        { const char* l[] = { "Up next", "Playlists" }; const int v[] = { 0, 1 }; Segmented("mtab2", &g_miniTab, l, v, 2); }
        ImGui::SetCursorScreenPos(ImVec2(d0.x + 8 * S, d0.y + 66 * S));
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 5 * S);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2 * S));
        ImGui::BeginChild("##mdrawer", ImVec2(L.drawerSize.x - 16 * S, L.drawerSize.y - 76 * S), 0, ImGuiWindowFlags_NoBackground);
        float w = ImGui::GetContentRegionAvail().x;
        ImVec2 cp = ImGui::GetCursorScreenPos();
        if (!linkOn)
            ListMessage(cp.x + 4 * S, cp.y + 4 * S, w - 8 * S, "Pick songs from here",
                        "Turn on \"Link YouTube Music\" in Noirstrap (Overlay > Music panel) to see your queue and playlists here.");
        else {
            browserlink::State ls = browserlink::Get();
            const browserlink::Tab* tab = LinkTab(ls, cur);
            if (!tab) ListMessage(cp.x + 4 * S, cp.y + 4 * S, w - 8 * S, ls.connections ? "Open YouTube Music" : "Browser not linked",
                                  ls.connections ? "Open music.youtube.com in your browser." : "Set up the extension in Noirstrap (Overlay > Music panel).");
            else MiniDrawerRows(*tab, w, 10.f);
        }
        ImGui::Dummy(ImVec2(0, 6 * S));
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
    }

    ImGui::PopStyleVar();
    ImGui::End();
}

}

namespace ui {
// test hooks (--lang-audit walks every screen)
void TestSetPage(int p) { g_page = p; g_pageT0 = -10; }
void TestSetScroll(float y) { g_testScroll = y; }
void TestSetSetupStep(int s) { g_setupStep = s; }
}
