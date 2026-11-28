// Launch intro, the "What's new" screen and the updater screen (included by UI.cpp).
#include "Changelog.inl"

static const char* kTagline = "Roblox, in black and white.";

static float EaseInOut(float t) { t = Clamp01(t); return t < 0.5f ? 4 * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) * 0.5f; }
static float Hash01(int i, int k) {
    uint32_t h = (uint32_t)i * 374761393u + (uint32_t)k * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xffffff) / (float)0xffffff;
}
static std::string Upper(std::string s) { for (auto& ch : s) if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32); return s; }
static std::string ShortVer(const std::string& v) {   // "2.0.0" -> "2.0"
    std::string s = v;
    if (s.size() > 4 && s.compare(s.size() - 2, 2, ".0") == 0) s.resize(s.size() - 2);
    return s;
}

// Letter-spaced text (small caps labels, the tagline), one UTF-8 character at a time.
template <class F> static void ForEachChar(const char* s, F fn) {
    for (const char* p = s; *p;) {
        const char* e = p + 1;
        while (*e && ((unsigned char)*e & 0xC0) == 0x80) ++e;
        fn(p, e);
        p = e;
    }
}
static float SpacedWidth(ImFont* f, float px, const char* s, float sp) {
    float w = 0; int n = 0;
    ForEachChar(s, [&](const char* a, const char* b) { w += f->CalcTextSizeA(px, FLT_MAX, 0, a, b).x; ++n; });
    return w + sp * std::max(0, n - 1);
}
static void SpacedText(ImDrawList* dl, ImFont* f, float px, ImVec2 pos, ImU32 col, const char* s, float sp) {
    ForEachChar(s, [&](const char* a, const char* b) {
        dl->AddText(f, px, pos, col, a, b);
        pos.x += f->CalcTextSizeA(px, FLT_MAX, 0, a, b).x + sp;
    });
}

// Everything outside a circle of radius r around c, with a soft inner edge `feather` wide.
static void IrisCover(ImDrawList* dl, ImVec2 c, float r, float feather, float R, ImU32 col) {
    const int seg = 96;
    ImVec2 uv = dl->_Data->TexUvWhitePixel;
    ImU32 clear = col & ~IM_COL32_A_MASK;
    dl->PrimReserve(seg * 12, seg * 3);
    unsigned base = dl->_VtxCurrentIdx;
    for (int i = 0; i < seg; ++i) {
        float an = i * 6.2831853f / seg, cs = std::cos(an), sn = std::sin(an);
        dl->PrimWriteVtx(ImVec2(c.x + cs * r, c.y + sn * r), uv, clear);
        dl->PrimWriteVtx(ImVec2(c.x + cs * (r + feather), c.y + sn * (r + feather)), uv, col);
        dl->PrimWriteVtx(ImVec2(c.x + cs * R, c.y + sn * R), uv, col);
    }
    for (int i = 0; i < seg; ++i) {
        unsigned a = base + i * 3, b = base + ((i + 1) % seg) * 3;
        for (unsigned k = 0; k < 2; ++k) {
            dl->PrimWriteIdx((ImDrawIdx)(a + k)); dl->PrimWriteIdx((ImDrawIdx)(b + k)); dl->PrimWriteIdx((ImDrawIdx)(b + k + 1));
            dl->PrimWriteIdx((ImDrawIdx)(a + k)); dl->PrimWriteIdx((ImDrawIdx)(b + k + 1)); dl->PrimWriteIdx((ImDrawIdx)(a + k + 1));
        }
    }
}

// ------------------------------------------------------------------ launch intro
// Dust drifts up through a pool of light, a hairline grows and folds into the icon's tile, the N
// lands with a glint, the wordmark spells itself out over the tagline while a thin line fills,
// then an iris opens from the centre into the screen underneath (which starts its own entrance).
static double g_introT0 = -100;
// The intro's own clock: it only moves on frames that are actually drawn, and a slow frame (the app
// still loading, the window appearing) counts as one normal frame. So the intro always plays from
// the start, however long Noirstrap took to open.
static float g_introClock = 0.f;
static int g_introFrames = 0;
static bool g_introOn = false, g_introRevealed = false;

void StartIntro() {
    if (g_mo.intro == kIntroNone) { g_introOn = false; ResetAnim(); return; }   // animation set without an intro
    g_introOn = true; g_introRevealed = false; g_introT0 = ImGui::GetTime(); g_introClock = 0.f; g_introFrames = 0;
}

// Shared clock for every intro style: speed, click to skip, reveal the screen underneath at exitAt.
static bool IntroClock(float exitAt, float exitLen, float& t, float& ex) {
    float sp = MSpeed();
    if (++g_introFrames > 3)   // first frames: window still appearing; hold on frame zero
        g_introClock += std::min(ImGui::GetIO().DeltaTime, 1.f / 30.f);
    t = g_introClock * sp;
    if (ImGui::IsMouseClicked(0) && t < exitAt) { g_introClock = exitAt / sp; t = exitAt; }
    if (t >= exitAt && !g_introRevealed) { g_introRevealed = true; ResetAnim(); }
    ex = Clamp01((t - exitAt) / exitLen);
    if (ex >= 1.f) { g_introOn = false; return false; }
    return true;
}

// NOIR + STRAP centred on x, with spacing; reveal: how many letters are shown (fractional = fading in)
static void Wordmark(ImDrawList* dl, float cx, float y, float fs, float alpha, float sp, float reveal = 99.f, float* outRight = nullptr) {
    const char* word = "NOIRSTRAP";
    float total = 0, cw[9];
    for (int i = 0; i < 9; ++i) { char ch[2] = { word[i], 0 }; cw[i] = F.brand->CalcTextSizeA(fs, FLT_MAX, 0, ch).x; total += cw[i] + (i < 8 ? sp : 0); }
    float x = cx - total * 0.5f;
    for (int i = 0; i < 9; ++i) {
        float la = Clamp01(reveal - i);
        char ch[2] = { word[i], 0 };
        int g = i < 4 ? 255 : 125;
        if (la > 0) dl->AddText(F.brand, fs, ImVec2(x, y), IM_COL32(g, g, g, (int)(255 * la * alpha)), ch);
        x += cw[i] + sp;
        if (la > 0 && outRight) *outRight = x;
    }
}

static void IntroCinematic();
static void IntroFade();
static void IntroPulse();
static void IntroGlitch();
static void IntroTerminal();
static void IntroVoid();
static void IntroDecrypt();
static void IntroCRT();
static void IntroBreach();
bool IntroActive() { return g_introOn; }

void DrawIntro() {
    if (!g_introOn) return;
    switch (g_mo.intro) {
        case kIntroGlitch: IntroGlitch(); break;
        case kIntroTerminal: IntroTerminal(); break;
        case kIntroPulse: IntroPulse(); break;
        case kIntroFade: IntroFade(); break;
        case kIntroVoid: IntroVoid(); break;
        case kIntroDecrypt: IntroDecrypt(); break;
        case kIntroCRT: IntroCRT(); break;
        case kIntroBreach: IntroBreach(); break;
        default: IntroCinematic(); break;
    }
}

static void IntroCinematic() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(1.75f, 0.8f, t, ex)) return;

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    const float diag = std::sqrt(D.x * D.x + D.y * D.y);
    const ImU32 bg = IM_COL32(7, 7, 8, 255);
    if (ex <= 0.f) dl->AddRectFilled(ImVec2(0, 0), D, bg);
    else IrisCover(dl, mid, EaseInOut(ex) * diag * 0.64f, 150 * S, diag, bg);

    const float content = 1.f - EaseOut(ex / 0.42f);   // the mark fades out as the iris opens
    const float zoom = 1.f + 0.1f * EaseOut(ex);

    // light pool and dust
    RadialGlow(dl, ImVec2(mid.x, mid.y - 8 * S), std::max(D.x, D.y) * 0.55f, (int)(26 * EaseOut((t - 0.2f) / 0.8f) * content));
    const float span = D.y + 40 * S;
    for (int i = 0; i < 48; ++i) {
        float speed = (6 + 16 * Hash01(i, 3)) * S;
        float x = Hash01(i, 1) * D.x + std::sin(t * (0.4f + Hash01(i, 6)) + i) * 6 * S;
        float y = std::fmod(Hash01(i, 2) * span - t * speed + span * 4, span) - 20 * S;
        float prox = 1.f - Clamp01(std::hypot(x - mid.x, y - mid.y) / (std::max(D.x, D.y) * 0.6f));
        float tw = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(t * (1.5f + 2.5f * Hash01(i, 4)) + Hash01(i, 5) * 6.28f));
        int a = (int)(95 * prox * tw * EaseOut(t / 0.6f) * content);
        if (a > 2) dl->AddCircleFilled(ImVec2(x, y), (0.7f + 1.3f * Hash01(i, 7)) * S, IM_COL32(255, 255, 255, a), 8);
    }

    // the block (tile, wordmark, tagline, line) is centred as a whole
    const float L = std::clamp(std::min(D.x, D.y) * 0.3f, 56 * S, 96 * S) * zoom;
    const float fs = F.brand->LegacySize * 0.86f * S * zoom, tfs = F.tiny->LegacySize * 0.95f * S * zoom;
    const float blockH = L + 18 * S * zoom + fs + 14 * S * zoom + tfs + 18 * S * zoom;
    const ImVec2 c(mid.x, mid.y - blockH * 0.5f + L * 0.5f);

    // 1) a hairline grows out from the centre with a spark on each end, 2) folds into the tile's outline
    float grow = EaseOut(t / 0.42f), fold = EaseOut((t - 0.32f) / 0.45f);
    float w = ImLerp(L * 1.8f * grow, L, fold), h = ImLerp(1.5f * S, L, fold);
    float outlineA = (1.f - Clamp01((t - 0.82f) / 0.18f)) * content;
    if (outlineA > 0) {
        dl->AddRect(ImVec2(c.x - w * 0.5f, c.y - h * 0.5f), ImVec2(c.x + w * 0.5f, c.y + h * 0.5f),
                    IM_COL32(255, 255, 255, (int)(255 * outlineA)), L * 0.22f * fold, 0, 1.5f * S);
        if (fold < 0.05f && grow > 0.02f)
            for (int sg = -1; sg <= 1; sg += 2) {
                ImVec2 e(c.x + sg * w * 0.5f, c.y);
                dl->AddCircleFilled(e, 7 * S, IM_COL32(255, 255, 255, (int)(36 * outlineA)), 16);
                dl->AddCircleFilled(e, 2 * S, IM_COL32(255, 255, 255, (int)(235 * outlineA)), 12);
            }
    }
    // 3) the tile fills in and the N lands
    if (t > 0.72f) {
        float land = EaseOutBack((t - 0.72f) / 0.45f);
        float glow = 0.75f * (1.f - Clamp01((t - 1.05f) / 0.6f));
        Logo(dl, c, L * (0.86f + 0.14f * land), Clamp01((t - 0.72f) / 0.22f) * content, glow);
    }
    // 4) one glint across the tile
    float sh = (t - 1.0f) / 0.45f;
    if (sh > 0.f && sh < 1.f) {
        ImVec2 a(c.x - L * 0.5f, c.y - L * 0.5f), b(c.x + L * 0.5f, c.y + L * 0.5f);
        float x = a.x - L * 0.4f + L * 1.8f * EaseOut(sh), bw = L * 0.35f;
        int ga = (int)(52 * content);
        dl->PushClipRect(a, b, true);
        dl->AddRectFilledMultiColor(ImVec2(x - bw, a.y), ImVec2(x, b.y), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, ga), IM_COL32(255, 255, 255, ga), IM_COL32(255, 255, 255, 0));
        dl->AddRectFilledMultiColor(ImVec2(x, a.y), ImVec2(x + bw, b.y), IM_COL32(255, 255, 255, ga), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, ga));
        dl->PopClipRect();
    }
    // 5) the wordmark spells itself out, letters tightening into place
    const char* word = "NOIRSTRAP";
    float sp = 4 * S * zoom, total = 0, cw[9];
    for (int i = 0; i < 9; ++i) { char ch[2] = { word[i], 0 }; cw[i] = F.brand->CalcTextSizeA(fs, FLT_MAX, 0, ch).x; total += cw[i] + (i < 8 ? sp : 0); }
    float x = c.x - total * 0.5f, y = c.y + L * 0.5f + 18 * S * zoom;
    for (int i = 0; i < 9; ++i) {
        float la = EaseOut((t - 0.86f - i * 0.045f) / 0.35f);
        char ch[2] = { word[i], 0 };
        int g = i < 4 ? 255 : 125;
        if (la > 0) dl->AddText(F.brand, fs, ImVec2(x + (1 - la) * 10 * S, y + (1 - la) * 8 * S), IM_COL32(g, g, g, (int)(255 * la * content)), ch);
        x += cw[i] + sp;
    }
    // 6) the tagline settles in under it (letter spacing closes up), and a thin line fills from the middle
    std::string tag = Upper(T(kTagline));
    float tg = EaseOut((t - 1.15f) / 0.55f);
    float tsp = (2.2f + 5.f * (1 - tg)) * S * zoom;
    float tw = SpacedWidth(F.tiny, tfs, tag.c_str(), tsp);
    float ty = y + fs + 14 * S * zoom;
    if (tg > 0) SpacedText(dl, F.tiny, tfs, ImVec2(mid.x - tw * 0.5f, ty), IM_COL32(150, 150, 150, (int)(255 * tg * content)), tag.c_str(), tsp);
    float lw = 110 * S * zoom, ly = ty + tfs + 18 * S * zoom, lf = EaseInOut((t - 0.25f) / 1.4f);
    float la = content * Clamp01(t / 0.4f);
    dl->AddRectFilled(ImVec2(mid.x - lw * 0.5f, ly), ImVec2(mid.x + lw * 0.5f, ly + 1.5f * S), IM_COL32(255, 255, 255, (int)(26 * la)));
    dl->AddRectFilled(ImVec2(mid.x - lw * 0.5f * lf, ly), ImVec2(mid.x + lw * 0.5f * lf, ly + 1.5f * S), IM_COL32(255, 255, 255, (int)(210 * la)));
}

// ------------------------------------------------------------------ what's new
// ---- Fade: the mark and the name simply appear, then the cover fades away
static void IntroFade() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(1.0f, 0.5f, t, ex)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    float cover = 1.f - EaseInOut(ex);
    dl->AddRectFilled(ImVec2(0, 0), D, IM_COL32(7, 7, 8, (int)(255 * cover)));
    float content = cover * cover;
    float L = std::clamp(std::min(D.x, D.y) * 0.3f, 56 * S, 96 * S);
    RadialGlow(dl, mid, std::max(D.x, D.y) * 0.5f, (int)(20 * content * EaseOut(t / 0.6f)));
    float la = EaseOut(t / 0.35f);
    Logo(dl, ImVec2(mid.x, mid.y - L * 0.35f), L * (0.94f + 0.06f * la), la * content, 0.4f * (1 - Clamp01(t / 0.9f)));
    float fs = F.brand->LegacySize * 0.86f * S;
    float wa = EaseOut((t - 0.2f) / 0.4f);
    Wordmark(dl, mid.x, mid.y + L * 0.3f + (1 - wa) * 6 * S, fs, wa * content, 4 * S);
    std::string tag = Upper(T(kTagline));
    float tfs = F.tiny->LegacySize * 0.95f * S, tw = SpacedWidth(F.tiny, tfs, tag.c_str(), 2.2f * S);
    float ta = EaseOut((t - 0.4f) / 0.4f);
    SpacedText(dl, F.tiny, tfs, ImVec2(mid.x - tw * 0.5f, mid.y + L * 0.3f + fs + 14 * S), IM_COL32(150, 150, 150, (int)(255 * ta * content)), tag.c_str(), 2.2f * S);
}

// ---- Heartbeat: the tile beats twice, each beat sends out a ring, then the ring opens the screen
static void IntroPulse() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(1.35f, 0.6f, t, ex)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    const float diag = std::sqrt(D.x * D.x + D.y * D.y);
    const ImU32 bg = IM_COL32(7, 7, 8, 255);
    float R = EaseInOut(ex) * diag * 0.64f;
    if (ex <= 0.f) dl->AddRectFilled(ImVec2(0, 0), D, bg);
    else {
        IrisCover(dl, mid, R, 50 * S, diag, bg);
        dl->AddCircle(mid, R, IM_COL32(255, 255, 255, (int)(120 * (1 - ex))), 96, 2.f * S);
    }
    float content = 1.f - EaseOut(ex / 0.35f);
    float L = std::clamp(std::min(D.x, D.y) * 0.3f, 56 * S, 96 * S);
    ImVec2 c(mid.x, mid.y - L * 0.3f);
    const float beats[2] = { 0.32f, 0.7f };
    float bump = 0;
    for (float b : beats) {
        float d = (t - b) / 0.07f;
        bump += 0.13f * std::exp(-d * d);
        float rt = (t - b) / 0.9f;
        if (rt > 0 && rt < 1) {
            float r = L * 0.55f + EaseOut(rt) * L * 2.6f;
            dl->AddCircle(c, r, IM_COL32(255, 255, 255, (int)(150 * (1 - rt) * content)), 96, (2.5f - 1.5f * rt) * S);
        }
    }
    RadialGlow(dl, c, L * (2.f + bump * 6), (int)((18 + 160 * bump) * content));
    float la = EaseOut(t / 0.22f);
    Logo(dl, c, L * (0.9f + 0.1f * la + bump), la * content, std::min(1.f, bump * 6));
    float fs = F.brand->LegacySize * 0.86f * S;
    float wa = EaseOut((t - 0.75f) / 0.4f);
    Wordmark(dl, mid.x, c.y + L * 0.5f + 20 * S, fs, wa * content, (4 + 6 * (1 - wa)) * S);
}

// ---- Glitch: the mark tears into jittering strips, settles, glitches once more, then the screen slices open
static void IntroGlitch() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(1.45f, 0.55f, t, ex)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    const ImU32 bg = IM_COL32(7, 7, 8, 255);
    const int slices = 14;
    if (ex <= 0.f) dl->AddRectFilled(ImVec2(0, 0), D, bg);
    else for (int i = 0; i < slices; ++i) {   // the cover leaves in strips, alternating sides
        float k = Clamp01((ex - (i % 4) * 0.06f) / 0.76f);
        k = k * k * k;
        float dir = (i % 2) ? 1.f : -1.f;
        float y0 = D.y * i / slices, y1 = D.y * (i + 1) / slices + 1;
        dl->AddRectFilled(ImVec2(dir * k * D.x, y0), ImVec2(D.x + dir * k * D.x, y1), bg);
    }
    float content = 1.f - Clamp01(ex / 0.25f);
    if (content <= 0) return;
    int frame = (int)(t * 30.f);
    float settle = 1.f - EaseOut(t / 0.9f);
    float burst = std::exp(-std::pow((t - 1.15f) / 0.05f, 2.f));
    float amp = (settle + burst) * 26 * S;
    bool flick = t < 0.45f && MHash(frame * 1.7f) < 0.35f;
    if (flick) return;
    float L = std::clamp(std::min(D.x, D.y) * 0.3f, 56 * S, 96 * S);
    ImVec2 c(mid.x, mid.y - L * 0.35f);
    float fs = F.brand->LegacySize * 0.86f * S;
    float wy = c.y + L * 0.5f + 20 * S;
    float top = c.y - L * 0.6f, bot = wy + fs + 6 * S;
    int strips = 10;
    for (int k = 0; k < strips; ++k) {
        float y0 = top + (bot - top) * k / strips, y1 = top + (bot - top) * (k + 1) / strips;
        float dx = (MHash(frame * 3.1f + k * 7.7f) - 0.5f) * 2.f * amp * (MHash(k * 1.3f + frame) > 0.5f ? 1.f : 0.2f);
        dl->PushClipRect(ImVec2(0, y0), ImVec2(D.x, y1), true);
        if (amp > 1 * S) {   // ghost copy, like a split signal
            Logo(dl, ImVec2(c.x + dx + 5 * S, c.y), L, 0.25f * content, 0.f);
            Wordmark(dl, mid.x + dx + 5 * S, wy, fs, 0.25f * content, 4 * S);
        }
        Logo(dl, ImVec2(c.x + dx, c.y), L, content, 0.f);
        Wordmark(dl, mid.x + dx, wy, fs, content * EaseOut((t - 0.2f) / 0.3f), 4 * S);
        dl->PopClipRect();
    }
    for (int i = 0; i < 6; ++i) {   // noise lines
        if (MHash(frame * 0.9f + i * 13.f) > settle * 0.8f + burst * 0.9f) continue;
        float y = MHash(frame + i * 5.3f) * D.y, x = MHash(frame * 2.f + i) * D.x, w = (40 + 220 * MHash(i + frame * 1.1f)) * S;
        dl->AddRectFilled(ImVec2(x - w * 0.5f, y), ImVec2(x + w * 0.5f, y + (1 + 2 * MHash(i * 9.f + frame)) * S), IM_COL32(255, 255, 255, (int)(140 * content)));
    }
    std::string tag = Upper(T(kTagline));
    float tfs = F.tiny->LegacySize * 0.95f * S, tw = SpacedWidth(F.tiny, tfs, tag.c_str(), 2.2f * S);
    float ta = EaseOut((t - 0.95f) / 0.3f) * (burst > 0.3f ? 0.3f : 1.f);
    SpacedText(dl, F.tiny, tfs, ImVec2(mid.x - tw * 0.5f, bot + 10 * S), IM_COL32(150, 150, 150, (int)(255 * ta * content)), tag.c_str(), 2.2f * S);
}

// ---- Terminal: a short boot log types itself, the name is typed in big, then the screen opens like shutters
static void IntroTerminal() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(2.0f, 0.5f, t, ex)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    const ImU32 bg = IM_COL32(7, 7, 8, 255);
    float k = EaseInOut(ex), half = D.y * 0.5f * (1 - k);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(D.x, half), bg);
    dl->AddRectFilled(ImVec2(0, D.y - half), D, bg);
    if (ex > 0 && ex < 1) {
        dl->AddLine(ImVec2(0, half), ImVec2(D.x, half), IM_COL32(255, 255, 255, (int)(160 * (1 - ex))), 1.5f * S);
        dl->AddLine(ImVec2(0, D.y - half), ImVec2(D.x, D.y - half), IM_COL32(255, 255, 255, (int)(160 * (1 - ex))), 1.5f * S);
    }
    float content = 1.f - Clamp01(ex / 0.3f);
    if (content <= 0) return;
    for (float y = 0; y < D.y; y += 3 * S) dl->AddLine(ImVec2(0, y), ImVec2(D.x, y), IM_COL32(0, 0, 0, (int)(60 * content)), 1.f);
    float fsz = F.tiny->LegacySize * 1.02f * S, lh = 19 * S;
    float fs = F.brand->LegacySize * 1.1f * S;
    float x0 = mid.x - 170 * S, y0 = mid.y - 74 * S;
    std::string cmd = "> noirstrap --start";
    struct Out { const char* text; float at; };
    struct Out2 { const char* label; const char* value; float at; };
    const Out2 outs[] = { { "profile", "ok", 0.55f }, { "roblox", "ready", 0.72f }, { "multi-instance", "on", 0.88f } };
    int n = (int)std::clamp((t - 0.05f) / 0.4f * cmd.size(), 0.f, (float)cmd.size());
    bool blink = std::fmod(t, 0.5f) < 0.3f;
    std::string shown = cmd.substr(0, n);
    dl->AddText(F.tiny, fsz, ImVec2(x0, y0), IM_COL32(230, 230, 230, (int)(255 * content)), shown.c_str());
    if (t < 0.5f) {
        float cx = x0 + F.tiny->CalcTextSizeA(fsz, FLT_MAX, 0, shown.c_str()).x + 2 * S;
        if (blink) dl->AddRectFilled(ImVec2(cx, y0 + 2 * S), ImVec2(cx + 7 * S, y0 + fsz), IM_COL32(230, 230, 230, (int)(255 * content)));
    }
    for (int i = 0; i < 3; ++i) {   // label, dotted leader, value in one column
        if (t < outs[i].at) continue;
        float y = y0 + lh * (i + 1);
        const char* lb = T(outs[i].label);
        float lw = F.tiny->CalcTextSizeA(fsz, FLT_MAX, 0, lb).x, vx = x0 + 190 * S;
        ImU32 dim = IM_COL32(130, 130, 130, (int)(255 * content));
        dl->AddText(F.tiny, fsz, ImVec2(x0 + 12 * S, y), dim, lb);
        for (float dx = x0 + 12 * S + lw + 6 * S; dx < vx - 6 * S; dx += 5 * S) dl->AddCircleFilled(ImVec2(dx, y + fsz * 0.72f), 0.8f * S, IM_COL32(130, 130, 130, (int)(160 * content)), 4);
        dl->AddText(F.tiny, fsz, ImVec2(vx, y), IM_COL32(220, 220, 220, (int)(255 * content)), T(outs[i].value));
    }
    if (t >= 1.05f) {
        float reveal = (t - 1.05f) / 0.42f * 9.f;
        float right = x0;
        // left-aligned wordmark: centre it on a point so its left edge sits at x0
        float total = 0; const char* word = "NOIRSTRAP";
        for (int i = 0; i < 9; ++i) { char ch[2] = { word[i], 0 }; total += F.brand->CalcTextSizeA(fs, FLT_MAX, 0, ch).x + (i < 8 ? 3 * S : 0); }
        float wy = y0 + lh * 4 + 10 * S;
        Wordmark(dl, x0 + total * 0.5f, wy, fs, content, 3 * S, reveal, &right);
        if (blink || reveal < 9) dl->AddRectFilled(ImVec2(right + 2 * S, wy + 3 * S), ImVec2(right + 14 * S, wy + fs - 2 * S), IM_COL32(255, 255, 255, (int)(255 * content)));
    }
    if (t >= 1.55f) {
        std::string tag = Upper(T(kTagline));
        float ta = EaseOut((t - 1.55f) / 0.3f);
        SpacedText(dl, F.tiny, F.tiny->LegacySize * 0.95f * S, ImVec2(x0, y0 + lh * 4 + 18 * S + fs), IM_COL32(150, 150, 150, (int)(255 * ta * content)), tag.c_str(), 2.2f * S);
    }
}

// Draws NOIRSTRAP letter by letter at fixed cells; letter i shows glyph(i) while scrambled.
// resolveAt(i) < t: real letter. Positions use the real letters' widths so nothing jumps.
template <class F1>
static void ScrambleWord(ImDrawList* dl, float cx, float y, float fs, float sp, float alpha, float t, F1 resolveAt, float startAt) {
    const char* word = "NOIRSTRAP";
    float total = 0, cw[9];
    for (int i = 0; i < 9; ++i) { char ch[2] = { word[i], 0 }; cw[i] = F.brand->CalcTextSizeA(fs, FLT_MAX, 0, ch).x; total += cw[i] + (i < 8 ? sp : 0); }
    float x = cx - total * 0.5f;
    for (int i = 0; i < 9; ++i) {
        if (t >= startAt + i * 0.025f) {
            bool done = t >= resolveAt(i);
            char ch[2] = { done ? word[i] : Glyph(i * 17.3f + std::floor(t * 26.f) * 3.1f), 0 };
            float gw = F.brand->CalcTextSizeA(fs, FLT_MAX, 0, ch).x;
            int g = done ? (i < 4 ? 255 : 125) : 170;
            dl->AddText(F.brand, fs, ImVec2(x + (cw[i] - gw) * 0.5f, y), IM_COL32(g, g, g, (int)(255 * alpha)), ch);
        }
        x += cw[i] + sp;
    }
}

// ---- Void: one point of light in the black stretches into a slit, the slit opens into the mark
static void IntroVoid() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(1.9f, 0.8f, t, ex)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    float cover = 1.f - EaseInOut(Clamp01((ex - 0.25f) / 0.75f));
    dl->AddRectFilled(ImVec2(0, 0), D, IM_COL32(0, 0, 0, (int)(255 * cover)));
    float content = 1.f - EaseOut(ex / 0.35f);
    if (content <= 0) return;
    float L = std::clamp(std::min(D.x, D.y) * 0.3f, 56 * S, 96 * S);
    ImVec2 c(mid.x, mid.y - L * 0.3f);
    float dot = EaseOut(t / 0.3f), stretch = EaseInOut((t - 0.3f) / 0.4f), open = EaseInOut((t - 0.72f) / 0.45f);
    float w = ImLerp(ImLerp(2 * S, 3 * S, dot), L * 1.7f, stretch);
    w = ImLerp(w, L, open);
    float h = ImLerp(ImLerp(0.f, 3 * S, dot), 1.2f * S, stretch);
    h = ImLerp(h, L, open);
    if (open < 1.f) {   // the light itself: glow, then a hairline
        RadialGlow(dl, c, (30 + 90 * stretch) * S, (int)(70 * dot * (1 - open) * content));
        dl->AddRectFilled(ImVec2(c.x - w * 0.5f, c.y - h * 0.5f), ImVec2(c.x + w * 0.5f, c.y + h * 0.5f), IM_COL32(255, 255, 255, (int)(255 * (1 - open * 0.7f) * content)), h * 0.5f);
    }
    if (open > 0.f) {   // the slit opens and the tile is behind it
        dl->PushClipRect(ImVec2(c.x - w * 0.5f, c.y - h * 0.5f), ImVec2(c.x + w * 0.5f, c.y + h * 0.5f), true);
        Logo(dl, c, L, content, 0.f);
        dl->PopClipRect();
        dl->AddRect(ImVec2(c.x - w * 0.5f, c.y - h * 0.5f), ImVec2(c.x + w * 0.5f, c.y + h * 0.5f), IM_COL32(255, 255, 255, (int)(200 * (1 - open) * content)), L * 0.22f * open, 0, 1.2f * S);
    }
    float wa = EaseOut((t - 1.15f) / 0.6f);
    float fs = F.brand->LegacySize * 0.8f * S;
    if (wa > 0) Wordmark(dl, mid.x, c.y + L * 0.5f + 22 * S, fs, wa * content, (4 + 10 * (1 - wa)) * S);
}

// ---- Decrypt: code rains behind, the name decodes letter by letter, the mark is scanned in
static void IntroDecrypt() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(1.9f, 0.55f, t, ex)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    float wy = D.y * EaseInOut(ex);   // leaves as a wipe from the top
    dl->PushClipRect(ImVec2(0, wy), D, true);
    dl->AddRectFilled(ImVec2(0, 0), D, IM_COL32(6, 6, 7, 255));
    BackdropWith(dl, ImVec2(0, 0), D, kBackRain, 1.6f);
    dl->PopClipRect();
    if (ex > 0) dl->AddLine(ImVec2(0, wy), ImVec2(D.x, wy), IM_COL32(255, 255, 255, (int)(200 * (1 - ex))), 1.5f * S);
    float content = 1.f - Clamp01(ex / 0.3f);
    if (content <= 0) return;
    float L = std::clamp(std::min(D.x, D.y) * 0.3f, 56 * S, 96 * S);
    ImVec2 c(mid.x, mid.y - L * 0.35f);
    RadialGlow(dl, mid, std::max(D.x, D.y) * 0.35f, (int)(40 * content));   // keeps the middle readable over the rain
    dl->AddRectFilled(ImVec2(mid.x - 170 * S, c.y - L * 0.65f), ImVec2(mid.x + 170 * S, c.y + L * 0.5f + 80 * S), IM_COL32(6, 6, 7, (int)(200 * content)), 12 * S);
    float la = Clamp01((t - 1.0f) / 0.35f);
    if (la > 0) {   // scanned in, top to bottom
        float sy = c.y - L * 0.5f + L * la;
        dl->PushClipRect(ImVec2(0, c.y - L * 0.5f - 2), ImVec2(D.x, sy), true);
        Logo(dl, c, L, content, 0.f);
        dl->PopClipRect();
        if (la < 1) dl->AddLine(ImVec2(c.x - L * 0.7f, sy), ImVec2(c.x + L * 0.7f, sy), IM_COL32(255, 255, 255, (int)(230 * content)), 1.5f * S);
    }
    float fs = F.brand->LegacySize * 0.86f * S;
    ScrambleWord(dl, mid.x, c.y + L * 0.5f + 20 * S, fs, 4 * S, content, t, [](int i) { return 0.35f + i * 0.075f; }, 0.1f);
    std::string tag = Upper(T(kTagline));
    float tfs = F.tiny->LegacySize * 0.95f * S, sp = 2.2f * S, tw = SpacedWidth(F.tiny, tfs, tag.c_str(), sp);
    if (t > 1.15f) {
        float x = mid.x - tw * 0.5f, y = c.y + L * 0.5f + 20 * S + fs + 14 * S;
        int n = (int)tag.size();
        for (int i = 0; i < n; ++i) {
            char real[2] = { tag[i], 0 };
            float adv = F.tiny->CalcTextSizeA(tfs, FLT_MAX, 0, real).x + sp;
            bool done = t >= 1.2f + i * 0.016f;
            char ch[2] = { done || tag[i] == ' ' ? tag[i] : Glyph(i * 5.1f + std::floor(t * 26.f)), 0 };
            dl->AddText(F.tiny, tfs, ImVec2(x, y), IM_COL32(done ? 150 : 90, done ? 150 : 90, done ? 150 : 90, (int)(255 * content)), ch);
            x += adv;
        }
    }
}

// ---- CRT: the tube powers on (line, then static), the picture settles; leaves by switching off
static void IntroCRT() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(1.7f, 0.75f, t, ex)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    float cover = 1.f - Clamp01((ex - 0.55f) / 0.45f);
    dl->AddRectFilled(ImVec2(0, 0), D, IM_COL32(0, 0, 0, (int)(255 * cover)));
    int frame = (int)(t * 24.f);
    // switching off: the picture squeezes to a line, then a dot
    float off = EaseInOut(ex / 0.4f), offDot = EaseInOut((ex - 0.3f) / 0.25f);
    float pw = D.x * (1 - offDot * 0.995f), ph = std::max(2 * S, D.y * (1 - off));
    if (ex > 0.55f) return;
    // switching on
    float lineOn = EaseOut(t / 0.12f), openOn = EaseOut((t - 0.12f) / 0.25f);
    if (t < 0.12f) { pw = D.x * lineOn; ph = 2 * S; }
    else if (ph > D.y * openOn) ph = std::max(2 * S, D.y * openOn);
    ImVec2 a(mid.x - pw * 0.5f, mid.y - ph * 0.5f), b(mid.x + pw * 0.5f, mid.y + ph * 0.5f);
    dl->PushClipRect(a, b, true);
    float flash = 1.f - Clamp01((t - 0.12f) / 0.3f);
    dl->AddRectFilled(a, b, IM_COL32(20, 20, 22, 255));
    if (flash > 0) dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, (int)(200 * flash)));
    float noise = 1.f - Clamp01((t - 0.3f) / 0.45f);
    if (noise > 0) StaticNoise(dl, a, b, 0.012f, (int)(160 * noise), frame);
    float pic = EaseOut((t - 0.4f) / 0.4f) * (0.9f + 0.1f * MHash(frame * 1.3f));
    float L = std::clamp(std::min(D.x, D.y) * 0.3f, 56 * S, 96 * S);
    ImVec2 c(mid.x + (MHash(frame * 2.1f) - 0.5f) * 6 * S * noise, mid.y - L * 0.35f);
    RadialGlow(dl, mid, std::max(D.x, D.y) * 0.45f, (int)(30 * pic));
    if (pic > 0) {
        Logo(dl, c, L, pic, 0.25f);
        Wordmark(dl, c.x, c.y + L * 0.5f + 20 * S, F.brand->LegacySize * 0.86f * S, pic, 4 * S);
    }
    float roll = std::fmod(t * 0.55f, 1.f);   // a soft bright bar rolls down the picture
    float ry = a.y + (b.y - a.y + 120 * S) * roll - 60 * S;
    dl->AddRectFilledMultiColor(ImVec2(a.x, ry - 50 * S), ImVec2(b.x, ry), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 16), IM_COL32(255, 255, 255, 16));
    for (float y = a.y; y < b.y; y += 3 * S) dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), IM_COL32(0, 0, 0, 70), 1.f);
    dl->PopClipRect();
    if (ex > 0) {   // the bright line / dot while switching off
        float glow = Clamp01(off * 1.2f) * (1 - Clamp01((ex - 0.45f) / 0.1f));
        dl->AddRectFilled(ImVec2(mid.x - pw * 0.5f, mid.y - 1.5f * S), ImVec2(mid.x + pw * 0.5f, mid.y + 1.5f * S), IM_COL32(255, 255, 255, (int)(230 * glow)), 2 * S);
        RadialGlow(dl, mid, (20 + 40 * offDot) * S, (int)(120 * glow * offDot));
    }
}

// ---- Breach: hex streams, lock-on brackets close in on the mark, the name snaps in, hard cut out
static void IntroBreach() {
    ImGuiIO& io = ImGui::GetIO();
    float t, ex;
    if (!IntroClock(1.6f, 0.5f, t, ex)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 D = io.DisplaySize, mid(D.x * 0.5f, D.y * 0.5f);
    const ImU32 bg = IM_COL32(6, 6, 7, 255);
    const int slices = 10;
    if (ex <= 0.f) dl->AddRectFilled(ImVec2(0, 0), D, bg);
    else for (int i = 0; i < slices; ++i) {   // hard cut: strips snap away in a scrambled order
        float k = Clamp01((ex - MHash(i * 3.3f) * 0.45f) / 0.35f);
        k = k > 0.5f ? 1.f : k * 0.3f;
        float y0 = D.y * i / slices, y1 = D.y * (i + 1) / slices + 1;
        float dir = MHash(i * 1.9f) > 0.5f ? 1.f : -1.f;
        if (k < 1.f) dl->AddRectFilled(ImVec2(dir * k * D.x, y0), ImVec2(D.x + dir * k * D.x, y1), bg);
    }
    float content = 1.f - Clamp01(ex / 0.15f);
    if (content <= 0) return;
    int frame = (int)(t * 30.f);
    // hex streams
    float fsz = F.tiny->LegacySize * 0.85f * S, lh = fsz * 1.3f;
    float streams = 1.f - Clamp01((t - 1.0f) / 0.5f);
    int rows = (int)(D.y / lh) + 2;
    float scroll = std::fmod(t * 420 * S, lh);
    for (int r = 0; r < rows && streams > 0; ++r) {
        if (MHash(r * 2.7f + std::floor(t * 8.f)) < 0.55f) continue;
        char line[64]; int n = 0;
        for (int k = 0; k < 8 && n < 60; ++k) {
            for (int q = 0; q < 4; ++q) line[n++] = Glyph(r * 11.f + k * 4.f + q + std::floor(t * 12.f)) ;
            line[n++] = ' '; line[n++] = ' ';
        }
        line[n] = 0;
        float x = MHash(r * 5.5f) * D.x * 0.6f;
        dl->AddText(F.tiny, fsz, ImVec2(x, r * lh - scroll), IM_COL32(255, 255, 255, (int)(34 * streams * content)), line);
    }
    float L = std::clamp(std::min(D.x, D.y) * 0.3f, 56 * S, 96 * S);
    ImVec2 c(mid.x, mid.y - L * 0.35f);
    // lock-on brackets
    float lock = EaseOutBack((t - 0.2f) / 0.4f);
    float blink = (t > 0.6f && t < 0.85f && std::fmod(t, 0.12f) < 0.06f) ? 0.2f : 1.f;
    float half = ImLerp(L * 2.2f, L * 0.62f, lock), arm = L * 0.22f;
    ImU32 bc = IM_COL32(255, 255, 255, (int)(230 * Clamp01((t - 0.15f) / 0.1f) * blink * content));
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sy = -1; sy <= 1; sy += 2) {
            ImVec2 p(c.x + sx * half, c.y + sy * half);
            dl->AddLine(p, ImVec2(p.x - sx * arm, p.y), bc, 2.f * S);
            dl->AddLine(p, ImVec2(p.x, p.y - sy * arm), bc, 2.f * S);
        }
    if (t > 0.62f) {
        bool on = t > 0.8f || MHash(frame * 1.7f) > 0.45f;
        if (on) Logo(dl, c, L, content, 0.f);
    }
    // progress hairline under the brackets
    float pr = EaseInOut((t - 0.1f) / 1.0f);
    float pw = L * 1.6f, py = c.y + L * 0.62f + 10 * S;
    dl->AddRectFilled(ImVec2(c.x - pw * 0.5f, py), ImVec2(c.x + pw * 0.5f, py + 1.5f * S), IM_COL32(255, 255, 255, (int)(30 * content)));
    dl->AddRectFilled(ImVec2(c.x - pw * 0.5f, py), ImVec2(c.x - pw * 0.5f + pw * pr, py + 1.5f * S), IM_COL32(255, 255, 255, (int)(220 * content)));
    // the name snaps in with sideways jumps
    float fs = F.brand->LegacySize * 0.86f * S;
    if (t > 0.85f) {
        Ent e = EnterWith(kEnterShift, 1.f, t, 0.85f, 0.3f, 14 * S, true);
        Wordmark(dl, mid.x + e.dx, py + 18 * S, fs, e.a * content, 4 * S);
    }
}

static bool g_wnFromApp = false;
void SetWhatsNewFromApp(bool v) { g_wnFromApp = v; }

static const char* kMonEn[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static const char* kMonEs[] = { "ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic" };
static std::string ReleaseDate(const Release& r) {
    char b[40];
    if (lang::Es()) snprintf(b, sizeof b, "%d %s %d", r.d, kMonEs[r.m - 1], r.y);
    else snprintf(b, sizeof b, "%s %d, %d", kMonEn[r.m - 1], r.d, r.y);
    return b;
}

static const char* TagLabel(int tag) { return T(tag == 0 ? "NEW" : tag == 1 ? "BETTER" : "FIX"); }
static float ChipPx() { return F.tiny->LegacySize * 0.8f * S; }
static float ChipColumn() {   // one width for every chip, so the text column lines up in both languages
    float w = 0;
    for (int i = 0; i < 3; ++i) w = std::max(w, SpacedWidth(F.tiny, ChipPx(), TagLabel(i), 1.2f * S));
    return std::max(60 * S, w + 18 * S);
}
static void TagChip(ImDrawList* dl, ImVec2 p, float w, int tag, float alpha) {
    const char* label = TagLabel(tag);
    float px = ChipPx(), h = 19 * S, tw = SpacedWidth(F.tiny, px, label, 1.2f * S);
    ImVec2 b(p.x + w, p.y + h);
    if (tag == 0) dl->AddRectFilled(p, b, IM_COL32(255, 255, 255, (int)(235 * alpha)), h * 0.5f);
    else dl->AddRect(p, b, IM_COL32(255, 255, 255, (int)((tag == 1 ? 110 : 55) * alpha)), h * 0.5f, 0, 1.f * S);
    ImU32 fg = tag == 0 ? IM_COL32(0, 0, 0, (int)(255 * alpha)) : IM_COL32(225, 225, 225, (int)((tag == 1 ? 255 : 170) * alpha));
    SpacedText(dl, F.tiny, px, ImVec2(p.x + (w - tw) * 0.5f, p.y + (h - px) * 0.5f - 1 * S), fg, label, 1.2f * S);
}

// Rows fade out as they scroll under the list's top or bottom edge.
struct ListEdge { float top, bottom; bool scrolledDown, atEnd; };
static float EdgeFade(float y, float rowH, const ListEdge& e) {
    const float k = 34 * S;
    float a = e.scrolledDown ? Clamp01((y + rowH * 0.5f - e.top) / k) : 1.f;
    float b = e.atEnd ? 1.f : Clamp01((e.bottom - y - 6 * S) / k);
    return a * b;
}

static void ChangeRow(const ChangeLine& l, float w, float chipW, ImU32 col, float alpha, const ListEdge& edge) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    const char* text = lang::Es() ? l.es : l.en;
    float textW = w - chipW - 14 * S;
    float rowH = ImGui::CalcTextSize(text, nullptr, false, textW).y;
    alpha *= EdgeFade(p.y, rowH, edge);
    TagChip(dl, ImVec2(p.x, p.y + 1 * S), chipW, l.tag, alpha);
    ImGui::SetCursorScreenPos(ImVec2(p.x + chipW + 14 * S, p.y));
    ImVec4 c = ImGui::ColorConvertU32ToFloat4(col); c.w *= alpha;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textW);
    ImGui::PushStyleColor(ImGuiCol_Text, c);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::SetCursorScreenPos(ImVec2(p.x, ImGui::GetCursorScreenPos().y + 7 * S));
    ImGui::Dummy(ImVec2(0, 0));
}

static void ReleaseHeader(const Release& r, float w, float alpha, const ListEdge& edge) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    alpha *= EdgeFade(p.y, 22 * S, edge);
    std::string v = ShortVer(r.ver);
    float vfs = F.semi->LegacySize * 1.08f * S;
    dl->AddText(F.semi, vfs, p, IM_COL32(240, 240, 240, (int)(255 * alpha)), v.c_str());
    float vw = F.semi->CalcTextSizeA(vfs, FLT_MAX, 0, v.c_str()).x;
    std::string nm = std::string("  ·  ") + (lang::Es() ? r.nameEs : r.nameEn);
    dl->AddText(F.semi, F.semi->LegacySize * S, ImVec2(p.x + vw, p.y + 1 * S), IM_COL32(135, 135, 135, (int)(255 * alpha)), nm.c_str());
    std::string dt = ReleaseDate(r);
    float dw = MeasureRaw(F.tiny, F.tiny->LegacySize, dt.c_str()).x;
    dl->AddText(F.tiny, F.tiny->LegacySize * S, ImVec2(p.x + w - dw, p.y + 4 * S), IM_COL32(95, 95, 95, (int)(255 * alpha)), dt.c_str());
    ImGui::Dummy(ImVec2(w, 28 * S));
}

void DrawWhatsNew() {
    ImGuiIO& io = ImGui::GetIO();
    RootBegin("##whatsnew");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y, pad = 40 * S;
    dl->AddRect(ImVec2(0, 0), io.DisplaySize, C_LINE);
    const float t = Since(g_animT0);
    const Release& cur = kReleases[0];
    const bool es = lang::Es();

    // header, like the setup screen
    float in = EaseOut(t / 0.45f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, in);
    Logo(dl, ImVec2(pad + 13 * S, 36 * S), 26 * S, in, 0.f);
    TextAt(dl, F.semi, F.semi->LegacySize, ImVec2(pad + 36 * S, 25 * S), C_TEXT, "Noirstrap");
    ImGui::PopStyleVar();

    // hero: "WHAT'S NEW" chip + date, the big version number with a metal sheen, the release name + tagline
    float h1 = EaseOut((t - 0.05f) / 0.5f);
    ImVec2 hp(pad - (1 - h1) * 16 * S, 80 * S);
    {
        const char* lab = T("WHAT'S NEW");
        float px = F.tiny->LegacySize * 0.85f * S, sp = 2.2f * S, tw = SpacedWidth(F.tiny, px, lab, sp);
        ImVec2 a = hp, b(hp.x + tw + 24 * S, hp.y + 22 * S);
        dl->AddRect(a, b, IM_COL32(255, 255, 255, (int)(90 * h1)), 11 * S, 0, 1.f * S);
        SpacedText(dl, F.tiny, px, ImVec2(a.x + 12 * S, a.y + (22 * S - px) * 0.5f - 1 * S), IM_COL32(230, 230, 230, (int)(255 * h1)), lab, sp);
        std::string dt = ReleaseDate(cur);
        dl->AddText(F.tiny, F.tiny->LegacySize * S, ImVec2(b.x + 12 * S, a.y + 3 * S), IM_COL32(105, 105, 105, (int)(255 * h1)), dt.c_str());
    }
    std::string big = ShortVer(cur.ver);
    const float bfs = F.hero->LegacySize * S;
    const ImVec2 bp(hp.x - 3 * S, hp.y + 28 * S);
    const ImVec2 bsz = F.hero->CalcTextSizeA(bfs, FLT_MAX, 0, big.c_str());
    const int ba = (int)(255 * h1);
    dl->AddText(F.hero, bfs, bp, IM_COL32(226, 226, 226, ba), big.c_str());
    {   // sheen: brighter copies of the number clipped to a band that sweeps across every few seconds
        float sw = std::fmod(std::max(0.f, t - 0.55f), 4.5f) / 1.1f;
        if (t > 0.55f && sw < 1.f) {
            float x = bp.x - 40 * S + (bsz.x + 80 * S) * EaseInOut(sw);
            const float bands[3] = { 30 * S, 17 * S, 7 * S };
            const int cols[3] = { 236, 247, 255 };
            for (int i = 0; i < 3; ++i) {
                dl->PushClipRect(ImVec2(x - bands[i], bp.y), ImVec2(x + bands[i], bp.y + bsz.y), true);
                dl->AddText(F.hero, bfs, bp, IM_COL32(cols[i], cols[i], cols[i], ba), big.c_str());
                dl->PopClipRect();
            }
        }
    }
    {
        float h2 = EaseOut((t - 0.18f) / 0.5f);
        float rx = bp.x + bsz.x + 24 * S + (1 - h2) * 12 * S;
        const char* name = es ? cur.nameEs : cur.nameEn;
        dl->AddText(F.title, F.title->LegacySize * 0.82f * S, ImVec2(rx, bp.y + 12 * S), IM_COL32(245, 245, 245, (int)(255 * h2)), name);
        std::string tag = Upper(T(kTagline));
        SpacedText(dl, F.tiny, F.tiny->LegacySize * 0.9f * S, ImVec2(rx + 1 * S, bp.y + 48 * S), IM_COL32(125, 125, 125, (int)(255 * h2)), tag.c_str(), 1.8f * S);
    }
    const float dy = bp.y + bsz.y + 12 * S;
    float dv = EaseOut((t - 0.25f) / 0.7f);
    dl->AddLine(ImVec2(pad, dy), ImVec2(pad + (W - pad * 2) * dv, dy), IM_COL32(255, 255, 255, 26), 1.f);

    // the list: this release in full, then every earlier one
    const float listTop = dy + 12 * S, listBot = H - pad - 48 * S - 16 * S;
    ImGui::SetCursorPos(ImVec2(pad - 4 * S, listTop));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4 * S, 8 * S));
    ImGui::BeginChild("##wnlist", ImVec2(W - pad * 2 + 8 * S, listBot - listTop), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    SmoothScroll();
    ListEdge edge{ ImGui::GetWindowPos().y, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y,
                   ImGui::GetScrollY() > 0.5f, ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 0.5f };
    const float lw = ImGui::GetContentRegionAvail().x - 12 * S, chipW = ChipColumn();
    for (int i = 0; i < cur.count; ++i) {
        float ra = EaseOut((t - 0.3f - i * 0.07f) / 0.45f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (1 - ra) * 10 * S);
        ChangeRow(cur.lines[i], lw, chipW, C_TEXT, ra, edge);
    }
    ImGui::Dummy(ImVec2(0, 12 * S));
    float ea = EaseOut((t - 0.6f) / 0.5f);
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        const char* lab = T("EARLIER UPDATES");
        float px = F.tiny->LegacySize * S;
        SpacedText(ImGui::GetWindowDrawList(), F.tiny, px, p, IM_COL32(150, 150, 150, (int)(255 * ea * EdgeFade(p.y, 16 * S, edge))), lab, 1.4f * S);
        ImGui::Dummy(ImVec2(0, 24 * S));
    }
    for (int r = 1; r < kReleaseCount; ++r) {
        ReleaseHeader(kReleases[r], lw, ea, edge);
        for (int i = 0; i < kReleases[r].count; ++i) ChangeRow(kReleases[r].lines[i], lw, chipW, C_DIM, ea * 0.95f, edge);
        ImGui::Dummy(ImVec2(0, 8 * S));
    }
    ImGui::EndChild();

    // footer
    float fa = EaseOut((t - 0.4f) / 0.5f);
    TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(pad, H - pad - 31 * S), IM_COL32(95, 95, 95, (int)(255 * fa)), "Thanks for using Noirstrap.");
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, fa);
    ImGui::SetCursorPos(ImVec2(W - pad - 180 * S, H - pad - 48 * S));
    if (Button(g_wnFromApp ? "Back" : "Let's go", ImVec2(180 * S, 48 * S)) || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        app::CloseWhatsNew();
    ImGui::PopStyleVar();

    TitleButtons(W);
    DrawToast(0);
    ImGui::End();
}

// ------------------------------------------------------------------ updater
// The new exe over an old install: icon in a progress ring, the three steps, and (while Roblox is
// open) the choice to wait or go now.
void DrawUpdate(UpdateView& v) {
    ImGuiIO& io = ImGui::GetIO();
    RootBegin("##update");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    dl->AddRect(ImVec2(0, 0), io.DisplaySize, C_LINE);
    const float t = Since(g_animT0), now = (float)ImGui::GetTime();
    static int lastStep = -1;
    static double stepAt = 0, doneAt = 0;
    if (v.step != lastStep) { lastStep = v.step; stepAt = ImGui::GetTime(); if (v.step >= 3) doneAt = ImGui::GetTime(); }
    const bool done = v.step >= 3 && !v.failed;
    const float in = EaseOut(t / 0.5f);
    const float dn = done ? EaseOut(Since(doneAt) / 0.6f) : 0.f;

    // ---- left: the icon in a progress ring
    static const float kFrac[3] = { 0.16f, 0.5f, 0.84f };
    float target = done ? 1.f : kFrac[std::clamp(v.step, 0, 2)] * (v.waiting ? 0.45f : 1.f);
    float frac = Approach(ImGui::GetID("updfrac"), target, 3.2f);
    const ImVec2 c(116 * S, H * 0.5f - 6 * S);
    const float R = 60 * S;
    dl->AddCircle(c, R, IM_COL32(255, 255, 255, (int)(24 * in)), 96, 2 * S);
    if (frac > 0.003f) {
        float a1 = -IM_PI * 0.5f + IM_PI * 2 * frac;
        dl->PathArcTo(c, R, -IM_PI * 0.5f, a1, 96);
        dl->PathStroke(IM_COL32(255, 255, 255, (int)(235 * in)), 0, 2.5f * S);
        ImVec2 hp(c.x + std::cos(a1) * R, c.y + std::sin(a1) * R);
        dl->AddCircleFilled(hp, 7 * S, IM_COL32(255, 255, 255, (int)(38 * in * (1 - dn))), 16);
        dl->AddCircleFilled(hp, 2.6f * S, IM_COL32(255, 255, 255, (int)(255 * in * (1 - dn))), 12);
    }
    if (v.waiting) {   // a slow orbit shows it's alive while it waits
        float a0 = now * 1.4f;
        dl->PathArcTo(c, R + 9 * S, a0, a0 + 0.8f, 24);
        dl->PathStroke(IM_COL32(255, 255, 255, (int)(70 * in)), 0, 1.5f * S);
    }
    float pulse = done ? (1.f - Clamp01((Since(doneAt) - 0.3f) / 1.2f)) : 0.15f + 0.1f * std::sin(now * 2.f);
    float pop = done ? EaseOutBack(Since(doneAt) / 0.5f) : 0.f;
    Logo(dl, c, 74 * S * (1.f + 0.05f * pop * (1.f - dn * 0.6f)), in, std::max(0.f, pulse) * 0.6f);
    if (done) {   // check badge on the tile's corner
        ImVec2 bc(c.x + 28 * S, c.y + 28 * S);
        float br = 12 * S * pop;
        dl->AddCircleFilled(bc, br + 2.5f * S * pop, IM_COL32(8, 8, 8, 255), 24);
        dl->AddCircleFilled(bc, br, IM_COL32(255, 255, 255, 255), 24);
        float k = br / 12.f;
        dl->AddLine(ImVec2(bc.x - 5 * k, bc.y), ImVec2(bc.x - 1.5f * k, bc.y + 3.5f * k), IM_COL32(0, 0, 0, 255), 2.2f * k);
        dl->AddLine(ImVec2(bc.x - 1.5f * k, bc.y + 3.5f * k), ImVec2(bc.x + 5.5f * k, bc.y - 4 * k), IM_COL32(0, 0, 0, 255), 2.2f * k);
    }

    // ---- right: what's happening
    const float rx = 222 * S, rw = W - rx - 36 * S;
    float y = 52 * S;
    {
        const char* chip = T(v.failed ? "UPDATE FAILED" : done ? "UPDATED" : "UPDATE");
        float px = F.tiny->LegacySize * 0.85f * S;
        SpacedText(dl, F.tiny, px, ImVec2(rx, y), IM_COL32(140, 140, 140, (int)(255 * in)), chip, 2.2f * S);
    }
    y += 22 * S;
    {
        std::string title = done ? Fmt1("You're on %s", ShortVer(v.to)) : T(v.failed ? "Couldn't update" : "Updating Noirstrap");
        float tfs = F.title->LegacySize * 0.92f;
        title = Ellipsize(F.title, tfs, title, rw);
        float ta = EaseOut((t - 0.08f) / 0.45f);
        dl->AddText(F.title, tfs * S, ImVec2(rx + (1 - ta) * 12 * S, y), IM_COL32(245, 245, 245, (int)(255 * ta)), title.c_str());
    }
    y += 42 * S;
    {   // versions: old -> new
        float va = EaseOut((t - 0.16f) / 0.45f);
        float fs = F.semi->LegacySize * S;
        std::string to = "v" + v.to;
        if (v.sameVersion) {
            std::string s = to + "  ·  " + T("new build");
            dl->AddText(F.semi, fs, ImVec2(rx, y), IM_COL32(200, 200, 200, (int)(255 * va)), s.c_str());
        } else {
            std::string from = v.from.empty() ? std::string(T("older version")) : "v" + v.from;
            dl->AddText(F.semi, fs, ImVec2(rx, y), IM_COL32(120, 120, 120, (int)(255 * va)), from.c_str());
            float fw = F.semi->CalcTextSizeA(fs, FLT_MAX, 0, from.c_str()).x;
            float ax = rx + fw + 14 * S + (done ? 0.f : (0.5f + 0.5f * std::sin(now * 3.f)) * 3 * S), ay = y + fs * 0.55f;
            ImU32 ac = IM_COL32(200, 200, 200, (int)(255 * va));
            dl->AddLine(ImVec2(ax, ay), ImVec2(ax + 16 * S, ay), ac, 1.5f * S);
            dl->AddLine(ImVec2(ax + 11 * S, ay - 4.5f * S), ImVec2(ax + 16 * S, ay), ac, 1.5f * S);
            dl->AddLine(ImVec2(ax + 11 * S, ay + 4.5f * S), ImVec2(ax + 16 * S, ay), ac, 1.5f * S);
            dl->AddText(F.semi, fs, ImVec2(rx + fw + 44 * S, y), IM_COL32(250, 250, 250, (int)(255 * va)), to.c_str());
        }
    }
    y += 38 * S;

    // ---- the three steps
    const char* steps[3] = { v.waiting ? "Waiting for Roblox to close" : "Closing the old version", "Installing the new version", "Starting Noirstrap" };
    for (int i = 0; i < 3; ++i) {
        float sa = EaseOut((t - 0.2f - i * 0.08f) / 0.4f);
        bool ok = i < v.step && !(v.failed && i == v.step);
        bool active = i == v.step && !done && !v.failed;
        bool bad = v.failed && i == std::min(v.step, 2);
        ImVec2 ic(rx + 9 * S, y + 10 * S);
        float pk = Approach(ImGui::GetID(steps[i]) + 11, ok ? 1.f : 0.f, 12.f);
        if (ok || pk > 0.01f) {
            float r = 8.5f * S * (0.6f + 0.4f * EaseOutBack(pk));
            dl->AddCircleFilled(ic, r, IM_COL32(255, 255, 255, (int)(255 * sa * pk)), 20);
            float k = r / (8.5f * S) * S;
            ImU32 kc = IM_COL32(0, 0, 0, (int)(255 * sa * pk));
            dl->AddLine(ImVec2(ic.x - 3.8f * k, ic.y + 0.2f * k), ImVec2(ic.x - 1.f * k, ic.y + 3 * k), kc, 1.8f * k);
            dl->AddLine(ImVec2(ic.x - 1.f * k, ic.y + 3 * k), ImVec2(ic.x + 4.2f * k, ic.y - 3.2f * k), kc, 1.8f * k);
        } else if (active) {
            float a0 = now * 5.f;
            dl->AddCircle(ic, 7.5f * S, IM_COL32(255, 255, 255, (int)(40 * sa)), 24, 1.5f * S);
            dl->PathArcTo(ic, 7.5f * S, a0, a0 + 1.9f, 20);
            dl->PathStroke(IM_COL32(255, 255, 255, (int)(255 * sa)), 0, 1.8f * S);
        } else if (bad) {
            dl->AddCircle(ic, 7.5f * S, IM_COL32(255, 255, 255, (int)(160 * sa)), 24, 1.5f * S);
            dl->AddLine(ImVec2(ic.x - 3 * S, ic.y - 3 * S), ImVec2(ic.x + 3 * S, ic.y + 3 * S), IM_COL32(255, 255, 255, (int)(220 * sa)), 1.5f * S);
            dl->AddLine(ImVec2(ic.x + 3 * S, ic.y - 3 * S), ImVec2(ic.x - 3 * S, ic.y + 3 * S), IM_COL32(255, 255, 255, (int)(220 * sa)), 1.5f * S);
        } else {
            dl->AddCircle(ic, 7.5f * S, IM_COL32(255, 255, 255, (int)(45 * sa)), 24, 1.2f * S);
        }
        ImU32 col = active ? C_TEXT : ok ? IM_COL32(165, 165, 165, 255) : bad ? C_TEXT : C_FAINT;
        ImVec4 cv = ImGui::ColorConvertU32ToFloat4(col); cv.w *= sa;
        dl->AddText(F.body, F.body->LegacySize * S, ImVec2(rx + 28 * S + (1 - sa) * 8 * S, y + 10 * S - F.body->LegacySize * S * 0.55f),
                    ImGui::ColorConvertFloat4ToU32(cv), T(steps[i]));
        y += 29 * S;
    }
    y += 6 * S;

    if (v.waiting) {
        ImGui::SetCursorPos(ImVec2(rx, y));
        ImGui::PushFont(F.tiny, F.tiny->LegacySize);
        Wrapped(C_DIM, "Roblox is open, so Noirstrap waits for you to close it and your game isn't interrupted. Update now does it right away (overlays blink off for a second).", rx + rw);
        ImGui::PopFont();
        float bw = (rw - 8 * S) * 0.5f;
        ImGui::SetCursorPos(ImVec2(rx, H - 34 * S - 42 * S));
        if (Button("Finish later", ImVec2(bw, 42 * S), Btn::Primary)) v.hideRequested = true;
        ImGui::SameLine(0, 8 * S);
        if (Button("Update now", ImVec2(bw, 42 * S), Btn::Ghost)) v.forceRequested = true;
    } else if (v.failed) {
        ImGui::SetCursorPos(ImVec2(rx, y));
        ImGui::PushFont(F.tiny, F.tiny->LegacySize);
        Wrapped(C_DIM, v.err.c_str(), rx + rw);
        ImGui::PopFont();
        ImGui::SetCursorPos(ImVec2(rx, H - 34 * S - 42 * S));
        if (Button("Close", ImVec2(140 * S, 42 * S), Btn::Ghost)) v.closeRequested = true;
    } else if (!done) {
        float na = EaseOut((t - 0.5f) / 0.5f);
        TextAt(dl, F.tiny, F.tiny->LegacySize, ImVec2(rx, y + 4 * S), IM_COL32(105, 105, 105, (int)(255 * na)), "Your settings, history and clips stay as they are.");
    } else {
        std::string tag = Upper(T(kTagline));
        float ta = EaseOut((Since(doneAt) - 0.2f) / 0.6f);
        SpacedText(dl, F.tiny, F.tiny->LegacySize * 0.9f * S, ImVec2(rx + (1 - ta) * 10 * S, y + 4 * S), IM_COL32(130, 130, 130, (int)(255 * ta)), tag.c_str(), 1.8f * S);
    }

    // hairline progress along the bottom edge
    dl->AddRectFilled(ImVec2(0, H - 2 * S), ImVec2(W * frac, H), IM_COL32(255, 255, 255, (int)(190 * in)));
    (void)stepAt;

    TitleButtons(W);
    ImGui::End();
}
