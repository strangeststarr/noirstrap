// Themes page (included by UI.cpp). Presets plus your own themes; see Theme.h for how recolouring works.

static std::string g_themeDelArm;                    // id of the theme whose Delete was clicked once
static std::string g_themePick;                      // which colour row has its picker open
static std::map<std::string, std::string> g_hexBuf;  // hex text while you type

static ImU32 TG(const theme::Colors& tc, int grey, int alpha = 255) { return theme::MapWith(tc, IM_COL32(grey, grey, grey, alpha)); }

// A tiny picture of the app in theme tc: sidebar, title, a card with a switch and a button.
static void ThemePreview(ImDrawList* dl, ImVec2 a, ImVec2 b, const theme::Colors& tc, float r) {
    theme::NoMapBegin(dl);
    float w = b.x - a.x, h = b.y - a.y;
    dl->AddRectFilled(a, b, TG(tc, 14), r);
    dl->AddRectFilled(a, ImVec2(a.x + w * 0.28f, b.y), TG(tc, 5), r, ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(a.x + w * 0.28f, a.y), ImVec2(a.x + w * 0.28f, b.y), TG(tc, 34));
    float sx = a.x + w * 0.05f, sw = w * 0.18f;
    dl->AddRectFilled(ImVec2(sx, a.y + h * 0.12f), ImVec2(sx + sw * 0.75f, a.y + h * 0.18f), TG(tc, 244), 2 * S);
    for (int i = 0; i < 4; ++i) {
        float y = a.y + h * (0.32f + i * 0.13f);
        if (i == 1) {
            dl->AddRectFilled(ImVec2(sx - w * 0.02f, y - h * 0.035f), ImVec2(sx + sw + w * 0.01f, y + h * 0.075f), TG(tc, 40), 3 * S);
            dl->AddRectFilled(ImVec2(sx - w * 0.02f, y - h * 0.01f), ImVec2(sx - w * 0.02f + 2 * S, y + h * 0.05f), TG(tc, 255));
        }
        dl->AddRectFilled(ImVec2(sx, y), ImVec2(sx + sw * (i == 1 ? 0.8f : 0.6f), y + h * 0.04f), TG(tc, i == 1 ? 244 : 150), 2 * S);
    }
    float cx = a.x + w * 0.34f, cw = w * 0.60f;
    dl->AddRectFilled(ImVec2(cx, a.y + h * 0.12f), ImVec2(cx + cw * 0.45f, a.y + h * 0.2f), TG(tc, 244), 2 * S);
    dl->AddRectFilled(ImVec2(cx, a.y + h * 0.26f), ImVec2(cx + cw * 0.8f, a.y + h * 0.3f), TG(tc, 150), 2 * S);
    ImVec2 ca(cx, a.y + h * 0.4f), cb(cx + cw, b.y - h * 0.1f);
    dl->AddRectFilled(ca, cb, TG(tc, 22), 6 * S);
    dl->AddRect(ca, cb, TG(tc, 44), 6 * S);
    float ch = cb.y - ca.y, pad = ch * 0.18f;
    dl->AddRectFilled(ImVec2(ca.x + pad, ca.y + pad), ImVec2(ca.x + cw * 0.45f, ca.y + pad + ch * 0.1f), TG(tc, 230), 2 * S);
    dl->AddRectFilled(ImVec2(ca.x + pad, ca.y + pad + ch * 0.2f), ImVec2(ca.x + cw * 0.38f, ca.y + pad + ch * 0.28f), TG(tc, 110), 2 * S);
    float th = ch * 0.2f, tx = cb.x - pad - th * 1.9f, ty = ca.y + pad;
    dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + th * 1.9f, ty + th), TG(tc, 255), th * 0.5f);
    dl->AddCircleFilled(ImVec2(tx + th * 1.4f, ty + th * 0.5f), th * 0.38f, TG(tc, 0), 16);
    ImVec2 ba(ca.x + pad, cb.y - pad - ch * 0.24f), bb(ca.x + pad + cw * 0.34f, cb.y - pad);
    dl->AddRectFilled(ba, bb, TG(tc, 238), 4 * S);
    dl->AddRectFilled(ImVec2(ba.x + (bb.x - ba.x) * 0.25f, (ba.y + bb.y) * 0.5f - 1.2f * S), ImVec2(bb.x - (bb.x - ba.x) * 0.25f, (ba.y + bb.y) * 0.5f + 1.2f * S), TG(tc, 0), 1 * S);
    dl->AddRectFilled(ImVec2(bb.x + pad * 0.6f, ba.y), ImVec2(bb.x + pad * 0.6f + cw * 0.26f, bb.y), TG(tc, 255, 18), 4 * S);
    dl->AddRect(ImVec2(bb.x + pad * 0.6f, ba.y), ImVec2(bb.x + pad * 0.6f + cw * 0.26f, bb.y), TG(tc, 255, 50), 4 * S);
    theme::NoMapEnd(dl);
}

static void SwatchDots(ImDrawList* dl, ImVec2 rightCenter, const theme::Colors& tc) {
    float r = 5.5f * S, gap = 3.5f * S;
    uint32_t cols[3] = { tc.bg, tc.mid, tc.fg };
    for (int i = 0; i < 3; ++i) {
        ImVec2 c(rightCenter.x - r - (2 - i) * (2 * r + gap), rightCenter.y);
        theme::NoMapBegin(dl);
        dl->AddCircleFilled(c, r, theme::Rgb(cols[i]), 16);
        theme::NoMapEnd(dl);
        dl->AddCircle(c, r + 0.5f * S, A(IM_COL32(255, 255, 255, 60)), 16, 1.f);
    }
}

// One tile: preview on top, name + colour dots below. Returns true when clicked.
static bool ThemeTile(const char* id, const char* name, const char* desc, const theme::Colors& tc, bool on, float tw, bool translate) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float th = 160 * S, ph = 96 * S;
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + tw, a.y + th);
    bool clicked = ImGui::InvisibleButton("t", ImVec2(tw, th));
    bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
    float sel = Approach(ImGui::GetID("sel"), on ? 1.f : 0.f, 12.f);
    dl->AddRectFilled(a, b, A(IM_COL32(255, 255, 255, (int)(8 + 10 * hv))), 12 * S);
    float lift = hv * 2 * S;
    ThemePreview(dl, ImVec2(a.x + 8 * S, a.y + 8 * S - lift), ImVec2(b.x - 8 * S, a.y + 8 * S + ph - lift), tc, 8 * S);
    float ny = a.y + ph + 18 * S;
    TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(a.x + 14 * S, ny), A(C_TEXT), translate ? T(name) : name);
    std::string d = Ellipsize(F.tiny, F.tiny->LegacySize, translate ? std::string(T(desc)) : std::string(desc), tw - 28 * S - 60 * S);
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(a.x + 14 * S, ny + 20 * S), A(C_FAINT), d.c_str());
    SwatchDots(dl, ImVec2(b.x - 12 * S, ny + 9 * S), tc);
    dl->AddRect(a, b, A(Mix(IM_COL32(255, 255, 255, (int)(24 + 30 * hv)), C_WHITE, sel)), 12 * S, 0, (1.f + sel) * S);
    if (sel > 0.01f) {   // check mark badge
        ImVec2 c(b.x - 20 * S, a.y + 20 * S);
        dl->AddCircleFilled(c, 10 * S * sel, A(C_WHITE), 20);
        dl->PathLineTo(ImVec2(c.x - 4.5f * S, c.y + 0.2f * S)); dl->PathLineTo(ImVec2(c.x - 1.2f * S, c.y + 3.5f * S)); dl->PathLineTo(ImVec2(c.x + 4.8f * S, c.y - 3.5f * S));
        dl->PathStroke(A(IM_COL32(0, 0, 0, (int)(255 * sel))), 0, 1.8f * S);
    }
    ImGui::PopID();
    return clicked;
}

static bool NewThemeTile(float tw) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float th = 160 * S;
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + tw, a.y + th);
    bool clicked = ImGui::InvisibleButton("newtheme", ImVec2(tw, th));
    bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
    dl->AddRectFilled(a, b, A(IM_COL32(255, 255, 255, (int)(4 + 12 * hv))), 12 * S);
    for (float x = a.x + 12 * S; x < b.x - 12 * S; x += 12 * S) {   // dashed edge
        dl->AddLine(ImVec2(x, a.y), ImVec2(std::min(x + 6 * S, b.x - 12 * S), a.y), A(IM_COL32(255, 255, 255, 60)));
        dl->AddLine(ImVec2(x, b.y), ImVec2(std::min(x + 6 * S, b.x - 12 * S), b.y), A(IM_COL32(255, 255, 255, 60)));
    }
    for (float y = a.y + 12 * S; y < b.y - 12 * S; y += 12 * S) {
        dl->AddLine(ImVec2(a.x, y), ImVec2(a.x, std::min(y + 6 * S, b.y - 12 * S)), A(IM_COL32(255, 255, 255, 60)));
        dl->AddLine(ImVec2(b.x, y), ImVec2(b.x, std::min(y + 6 * S, b.y - 12 * S)), A(IM_COL32(255, 255, 255, 60)));
    }
    ImVec2 c((a.x + b.x) * 0.5f, a.y + th * 0.4f);
    float r = (14 + 2 * hv) * S;
    dl->AddCircle(c, r, A(Mix(C_DIM, C_TEXT, hv)), 32, 1.4f * S);
    dl->AddLine(ImVec2(c.x - 6 * S, c.y), ImVec2(c.x + 6 * S, c.y), A(Mix(C_DIM, C_TEXT, hv)), 1.6f * S);
    dl->AddLine(ImVec2(c.x, c.y - 6 * S), ImVec2(c.x, c.y + 6 * S), A(Mix(C_DIM, C_TEXT, hv)), 1.6f * S);
    const char* l = T("Make your own");
    ImVec2 ts = MeasureRaw(F.semi, F.semi->LegacySize, l);
    TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(c.x - ts.x * 0.5f, c.y + r + 14 * S), A(Mix(C_DIM, C_TEXT, hv)), l);
    return clicked;
}

// "Background" / "Accent" / "Text": a swatch you click for a picker, and the hex code.
static bool ColorRow(const std::string& key, const char* label, const char* desc, std::string& hex) {
    bool changed = false;
    ImGui::PushID(label);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    uint32_t rgb = theme::ParseHex(hex, 0);
    bool open = g_themePick == key;
    ImVec2 a = ImGui::GetCursorScreenPos();
    float sw = 52 * S, sh = 36 * S;
    if (ImGui::InvisibleButton("sw", ImVec2(sw, sh))) g_themePick = open ? "" : key;
    bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    theme::NoMapBegin(dl);
    dl->AddRectFilled(a, ImVec2(a.x + sw, a.y + sh), theme::Rgb(rgb), 8 * S);
    theme::NoMapEnd(dl);
    dl->AddRect(a, ImVec2(a.x + sw, a.y + sh), A(IM_COL32(255, 255, 255, hov || open ? 120 : 50)), 8 * S, 0, (open ? 2.f : 1.f) * S);
    ImGui::SameLine(0, 14 * S);
    ImGui::BeginGroup();
    Text(F.semi, C_TEXT, "%s", label);
    Text(F.tiny, C_FAINT, "%s", desc);
    ImGui::EndGroup();
    float right = ImGui::GetWindowContentRegionMax().x;
    ImGui::SameLine(right - 120 * S);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (sh - ImGui::GetFrameHeight()) * 0.5f);
    std::string& buf = g_hexBuf[key];
    ImGuiID iid = ImGui::GetID("##hex");
    if (ImGui::GetActiveID() != iid) buf = hex;
    ImGui::SetNextItemWidth(120 * S);
    ImGui::PushFont(F.body, 0);
    if (ImGui::InputText("##hex", &buf, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_AutoSelectAll)) {
        uint32_t v = theme::ParseHex(buf, 0xFFFFFFFFu);
        if (v != 0xFFFFFFFFu) { hex = theme::Hex(v); changed = true; }
    }
    ImGui::PopFont();
    if (open) {
        ImGui::Dummy(ImVec2(0, 2 * S));
        float col[3] = { ((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f };
        ImDrawList* pdl = ImGui::GetWindowDrawList();
        theme::NoMapBegin(pdl);
        ImGui::SetNextItemWidth(250 * S);
        if (ImGui::ColorPicker3("##pick", col, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoLabel |
                                               ImGuiColorEditFlags_PickerHueBar | ImGuiColorEditFlags_NoAlpha)) {
            auto q = [](float f) { return (uint32_t)std::clamp((int)std::lround(f * 255.f), 0, 255); };
            hex = theme::Hex((q(col[0]) << 16) | (q(col[1]) << 8) | q(col[2]));
            changed = true;
        }
        theme::NoMapEnd(pdl);
    }
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0, 4 * S));
    return changed;
}

static void UseTheme(Config& c, const std::string& id) {
    c.theme.active = id;
    theme::Apply(c.theme);
    g_themeDelArm.clear();
    Dirty();
}

// ---- animation sets
static void MotionPreview(ImDrawList* dl, ImVec2 a, ImVec2 b, const MotionSet& m, float r) {
    dl->PushClipRect(a, b, true);
    dl->AddRectFilled(a, b, IM_COL32(8, 8, 9, 255), r);
    BackdropWith(dl, a, b, m.back, m.speed);
    float loop = 3.2f, lt = std::fmod((float)ImGui::GetTime(), loop);
    float w = b.x - a.x, h = b.y - a.y;
    ImVec2 c(a.x + w * 0.24f, a.y + h * 0.5f);
    Ent e0 = EnterWith(m.enter, m.speed, lt, 0.f, 0.55f, -12 * S, true);
    Ent e1 = EnterWith(m.enter, m.speed, lt, 0.18f, 0.45f, 10 * S, true);
    Ent e2 = EnterWith(m.enter, m.speed, lt, 0.3f, 0.45f, 10 * S, true);
    Ent e3 = EnterWith(m.enter, m.speed, lt, 0.4f, 0.45f, 14 * S, true);
    float fadeOut = 1.f - Clamp01((lt - (loop - 0.35f)) / 0.3f);
    if (m.enter == kEnterInstant) fadeOut = 1.f;
    Logo(dl, ImVec2(c.x + e0.dx, c.y + e0.dy), h * 0.36f, e0.a * fadeOut, 0.f);
    float x = a.x + w * 0.42f;
    dl->AddRectFilled(ImVec2(x + e1.dx, a.y + h * 0.3f + e1.dy), ImVec2(x + w * 0.36f + e1.dx, a.y + h * 0.38f + e1.dy), IM_COL32(244, 244, 244, AlphaI(e1.a * fadeOut)), 2 * S);
    dl->AddRectFilled(ImVec2(x + e2.dx, a.y + h * 0.46f + e2.dy), ImVec2(x + w * 0.26f + e2.dx, a.y + h * 0.51f + e2.dy), IM_COL32(150, 150, 150, AlphaI(e2.a * fadeOut)), 2 * S);
    dl->AddRectFilled(ImVec2(x + e3.dx, a.y + h * 0.62f + e3.dy), ImVec2(x + w * 0.42f + e3.dx, a.y + h * 0.76f + e3.dy), IM_COL32(240, 240, 240, AlphaI(e3.a * fadeOut)), 4 * S);
    dl->PopClipRect();
}

static bool MotionTile(const MotionSet& m, bool on, float tw) {
    ImGui::PushID(m.id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float th = 160 * S, ph = 96 * S;
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + tw, a.y + th);
    bool clicked = ImGui::InvisibleButton("m", ImVec2(tw, th));
    bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    float hv = Approach(ImGui::GetItemID(), hov ? 1.f : 0.f);
    float sel = Approach(ImGui::GetID("sel"), on ? 1.f : 0.f, 12.f);
    dl->AddRectFilled(a, b, A(IM_COL32(255, 255, 255, (int)(8 + 10 * hv))), 12 * S);
    MotionPreview(dl, ImVec2(a.x + 8 * S, a.y + 8 * S), ImVec2(b.x - 8 * S, a.y + 8 * S + ph), m, 8 * S);
    dl->AddRect(ImVec2(a.x + 8 * S, a.y + 8 * S), ImVec2(b.x - 8 * S, a.y + 8 * S + ph), A(IM_COL32(255, 255, 255, 30)), 8 * S);
    float ny = a.y + ph + 18 * S;
    TextAtRaw(dl, F.semi, F.semi->LegacySize, ImVec2(a.x + 14 * S, ny), A(C_TEXT), T(m.name));
    std::string d = Ellipsize(F.tiny, F.tiny->LegacySize, T(m.desc), tw - 28 * S);
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(a.x + 14 * S, ny + 20 * S), A(C_FAINT), d.c_str());
    char sp[16]; snprintf(sp, sizeof sp, "%.1fx", m.speed);
    ImVec2 ss = MeasureRaw(F.tiny, F.tiny->LegacySize, sp);
    TextAtRaw(dl, F.tiny, F.tiny->LegacySize, ImVec2(b.x - 14 * S - ss.x, ny + 3 * S), A(C_DIM), sp);
    dl->AddRect(a, b, A(Mix(IM_COL32(255, 255, 255, (int)(24 + 30 * hv)), C_WHITE, sel)), 12 * S, 0, (1.f + sel) * S);
    if (sel > 0.01f) {
        ImVec2 cc(b.x - 20 * S, a.y + 20 * S);
        dl->AddCircleFilled(cc, 10 * S * sel, A(C_WHITE), 20);
        dl->PathLineTo(ImVec2(cc.x - 4.5f * S, cc.y + 0.2f * S)); dl->PathLineTo(ImVec2(cc.x - 1.2f * S, cc.y + 3.5f * S)); dl->PathLineTo(ImVec2(cc.x + 4.8f * S, cc.y - 3.5f * S));
        dl->PathStroke(A(IM_COL32(0, 0, 0, (int)(255 * sel))), 0, 1.8f * S);
    }
    ImGui::PopID();
    return clicked;
}

static void UseMotion(Config& c, const MotionSet& m) {
    c.motion.set = m.id; c.motion.intro = m.intro; c.motion.enter = m.enter; c.motion.backdrop = m.back; c.motion.speed = m.speed;
    ApplyMotion(c.motion);
    g_pageT0 = ImGui::GetTime() - 0.32f;   // cards replay their entrance in the new style
    Dirty();
}

static void MotionSection(Config& c, int cols, float gap, float tw) {
    BeginCard("motion", "ANIMATIONS", "· intro, start menu, pages, background");
    for (auto& m : kMotionSets) if (c.motion.set == m.id) {   // a preset: the mixer shows its parts
        c.motion.intro = m.intro; c.motion.enter = m.enter; c.motion.backdrop = m.back; c.motion.speed = m.speed;
    }
    for (int i = 0; i < kMotionSetCount; ++i) {
        if (i % cols) ImGui::SameLine(0, gap);
        if (MotionTile(kMotionSets[i], c.motion.set == kMotionSets[i].id, tw)) UseMotion(c, kMotionSets[i]);
    }
    ImGui::Dummy(ImVec2(0, 8 * S));
    Text(F.semi, C_TEXT, "Mix your own");
    if (c.motion.set == "custom") { ImGui::SameLine(); Text(F.tiny, C_DIM, "· custom"); }
    ImGui::Dummy(ImVec2(0, 2 * S));
    bool ch = false;
    // two rows each: the same setting, split so the row fits
    auto rows = [&](const char* id, int* v, const char* const* names, const int* order, int n, int firstRow) {
        bool any = false;
        std::vector<const char*> l1, l2; std::vector<int> v1, v2;
        for (int i = 0; i < n; ++i) { (i < firstRow ? l1 : l2).push_back(names[order[i]]); (i < firstRow ? v1 : v2).push_back(order[i]); }
        std::string a = std::string(id) + "1", b = std::string(id) + "2";
        any |= Segmented(a.c_str(), v, l1.data(), v1.data(), (int)l1.size());
        any |= Segmented(b.c_str(), v, l2.data(), v2.data(), (int)l2.size());
        return any;
    };
    Text(F.tiny, C_DIM, "%s", "INTRO");
    ch |= rows("mi", &c.motion.intro, kIntroNames, kIntroOrder, kIntroCount, 5);
    Text(F.tiny, C_DIM, "%s", "ENTRANCES");
    ch |= rows("me", &c.motion.enter, kEnterNames, kEnterOrder, kEnterCount, 6);
    Text(F.tiny, C_DIM, "%s", "BACKGROUND");
    ch |= rows("mb", &c.motion.backdrop, kBackNames, kBackOrder, kBackCount, 5);
    ImGui::Dummy(ImVec2(0, 2 * S));
    ch |= SliderRow("Speed", &c.motion.speed, 0.5f, 2.f, "%.1fx", 110);
    if (ch) {
        c.motion.set = "custom";
        for (auto& m : kMotionSets)   // landed back on a preset's exact mix: show it as that preset
            if (m.intro == c.motion.intro && m.enter == c.motion.enter && m.back == c.motion.backdrop && std::fabs(m.speed - c.motion.speed) < 0.05f) c.motion.set = m.id;
        ApplyMotion(c.motion);
        Dirty();
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    if (Button("Play intro", ImVec2(0, 40 * S), Btn::Ghost)) StartIntro();
    ImGui::SameLine(0, 8 * S);
    if (Button("Replay entrances", ImVec2(0, 40 * S), Btn::Ghost)) g_pageT0 = ImGui::GetTime();
    ImGui::SameLine(0, 12 * S);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 12 * S);
    Text(F.tiny, C_FAINT, "The intro plays each time you open Noirstrap. Click to skip it.");
    EndCard();
}

static void PageThemes(Config& c) {
    PageHeader("Themes", "Colours and motion. Pick a look and it changes right away, or make your own.");
    float w = ImGui::GetContentRegionAvail().x - 44 * S;   // card padding
    int cols = std::max(2, (int)(w / (205 * S)));
    float gap = 12 * S, tw = (w - gap * (cols - 1)) / cols;

    BeginCard("presets", "PRESETS");
    int n = 0;
    const theme::Preset* ps = theme::Presets(n);
    for (int i = 0; i < n; ++i) {
        if (i % cols) ImGui::SameLine(0, gap);
        if (ThemeTile(ps[i].id, ps[i].name, ps[i].desc, ps[i].c, c.theme.active == ps[i].id, tw, true)) UseTheme(c, ps[i].id);
    }
    EndCard();

    BeginCard("mine", "YOUR THEMES");
    int k = 0;
    for (auto& t : c.theme.custom) {
        if (k++ % cols) ImGui::SameLine(0, gap);
        ThemeCfg one; one.custom.push_back(t); one.active = t.id;
        if (ThemeTile(t.id.c_str(), t.name.c_str(), Fmt1("Contrast %s", [&] { char b[16]; snprintf(b, sizeof b, "%.2fx", t.contrast); return std::string(b); }()).c_str(),
                      theme::Resolve(one), c.theme.active == t.id, tw, false))
            UseTheme(c, t.id);
    }
    if (k++ % cols) ImGui::SameLine(0, gap);
    if (NewThemeTile(tw)) {
        theme::Colors from = theme::Resolve(c.theme);
        CustomTheme t;
        t.id = "c" + std::to_string(GetTickCount64());
        int num = (int)c.theme.custom.size() + 1;
        t.name = Fmt1("My theme %s", std::to_string(num));
        t.bg = theme::Hex(from.bg); t.mid = theme::Hex(from.mid); t.fg = theme::Hex(from.fg); t.contrast = from.contrast;
        c.theme.custom.push_back(t);
        UseTheme(c, t.id);
        g_themePick.clear();
        Toast("New theme made from the current one");
    }
    EndCard();

    // ---- editor for the selected custom theme
    CustomTheme* ed = nullptr;
    for (auto& t : c.theme.custom) if (t.id == c.theme.active) ed = &t;
    if (ed) {
        if (ed->id == "ctest" && g_themePick.empty() && ImGui::GetFrameCount() < 5) g_themePick = "ctestmid";   // test (--theme new): picker open
        BeginCard("edit", "EDIT THEME");
        bool ch = false;
        ImGui::SetNextItemWidth(std::min(360 * S, ImGui::GetContentRegionAvail().x));
        if (ImGui::InputTextWithHint("##tname", T("Theme name"), &ed->name)) { if (ed->name.size() > 28) ed->name.resize(28); Dirty(); }
        ImGui::Dummy(ImVec2(0, 6 * S));
        ch |= ColorRow(ed->id + "bg", "Background", "The darkest colour: window and cards.", ed->bg);
        ch |= ColorRow(ed->id + "mid", "Accent", "Mid tones: secondary text, lines, glows.", ed->mid);
        ch |= ColorRow(ed->id + "fg", "Text and highlights", "The brightest colour: text, buttons, switches.", ed->fg);
        ImGui::Dummy(ImVec2(0, 2 * S));
        if (SliderRow("Contrast", &ed->contrast, 0.6f, 2.f, "%.2fx", 110)) ch = true;
        if (ch) { theme::Apply(c.theme); Dirty(); }
        ImGui::Dummy(ImVec2(0, 6 * S));
        if (Button("Swap light and dark", ImVec2(0, 40 * S), Btn::Ghost)) { std::swap(ed->bg, ed->fg); theme::Apply(c.theme); Dirty(); }
        ImGui::SameLine(0, 8 * S);
        if (Button("Duplicate", ImVec2(0, 40 * S), Btn::Ghost)) {
            CustomTheme d = *ed;
            d.id = "c" + std::to_string(GetTickCount64());
            d.name = Fmt1("%s copy", ed->name);
            c.theme.custom.push_back(d);
            UseTheme(c, d.id);
            ed = nullptr;
        }
        if (ed) {
            ImGui::SameLine(0, 8 * S);
            bool armed = g_themeDelArm == ed->id;
            if (Button(armed ? "Click again to delete" : "Delete theme", ImVec2(0, 40 * S), armed ? Btn::Primary : Btn::Subtle)) {
                if (!armed) g_themeDelArm = ed->id;
                else {
                    std::string gone = ed->id;
                    c.theme.custom.erase(std::remove_if(c.theme.custom.begin(), c.theme.custom.end(), [&](const CustomTheme& t) { return t.id == gone; }), c.theme.custom.end());
                    UseTheme(c, "noir");
                    Toast("Theme deleted");
                }
            }
        }
        EndCard();
    } else {
        Text(F.tiny, C_FAINT, "Pick one of your themes to edit its colours.");
        ImGui::Dummy(ImVec2(0, 6 * S));
    }
    MotionSection(c, cols, gap, tw);

    ImGui::PushFont(F.tiny, F.tiny->LegacySize);
    Wrapped(C_FAINT, "Themes recolour Noirstrap's own windows and panels. Cards and the stats overlay over your game stay black and white so they're easy to read on any map.");
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 20 * S));
}
