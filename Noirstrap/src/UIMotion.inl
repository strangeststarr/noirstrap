// Motion (included by UI.cpp, before anything animates): animation sets = launch intro style +
// how things enter (start menu, pages, cards) + the moving background + overall speed.
// Picked on the Themes page; the UI thread keeps its own copy in g_mo (ui::ApplyMotion).

// New styles are only ever appended (settings store the numbers).
enum IntroStyle { kIntroCinematic, kIntroGlitch, kIntroTerminal, kIntroPulse, kIntroFade, kIntroNone,
                  kIntroVoid, kIntroDecrypt, kIntroCRT, kIntroBreach, kIntroCount };
enum EnterStyle { kEnterSlide, kEnterRise, kEnterPop, kEnterFade, kEnterGlitch, kEnterDrop, kEnterInstant,
                  kEnterEmerge, kEnterStep, kEnterFlicker, kEnterShift, kEnterCount };
enum BackStyle  { kBackDrift, kBackStill, kBackStars, kBackAurora, kBackScan, kBackGrid, kBackVoid,
                  kBackRain, kBackStatic, kBackWire, kBackCount };

static const char* kIntroNames[] = { "Cinematic", "Glitch", "Terminal", "Heartbeat", "Fade", "None", "Void", "Decrypt", "CRT", "Breach" };
static const char* kEnterNames[] = { "Slide", "Rise", "Pop", "Fade", "Glitch", "Drop", "Instant", "Emerge", "Step", "Flicker", "Shift" };
static const char* kBackNames[]  = { "Drift", "Still", "Stars", "Aurora", "Scanlines", "Grid", "Void", "Code rain", "Static", "Wireframe" };
// order on screen (two rows each): calm first, then the glitch / terminal family
static const int kIntroOrder[] = { kIntroCinematic, kIntroFade, kIntroPulse, kIntroVoid, kIntroNone,
                                   kIntroGlitch, kIntroTerminal, kIntroDecrypt, kIntroCRT, kIntroBreach };
static const int kEnterOrder[] = { kEnterSlide, kEnterRise, kEnterPop, kEnterDrop, kEnterFade, kEnterEmerge,
                                   kEnterGlitch, kEnterStep, kEnterFlicker, kEnterShift, kEnterInstant };
static const int kBackOrder[]  = { kBackDrift, kBackStill, kBackStars, kBackAurora, kBackVoid,
                                   kBackScan, kBackGrid, kBackRain, kBackStatic, kBackWire };

struct MotionSet { const char* id; const char* name; const char* desc; int intro, enter, back; float speed; };
static const MotionSet kMotionSets[] = {
    { "cinematic", "Cinematic", "The original: iris reveal, soft slides.",   kIntroCinematic, kEnterSlide,   kBackDrift,  1.0f },
    { "void",      "Void",      "A slit of light in pure black.",            kIntroVoid,      kEnterEmerge,  kBackVoid,   1.0f },
    { "glitch",    "Glitch",    "Signal noise, jittery entrances.",          kIntroGlitch,    kEnterGlitch,  kBackScan,   1.15f },
    { "terminal",  "Terminal",  "Typed boot log on a dot grid.",             kIntroTerminal,  kEnterFade,    kBackGrid,   1.0f },
    { "decrypt",   "Decrypt",   "Scrambled code resolves into the name.",    kIntroDecrypt,   kEnterStep,    kBackRain,   1.0f },
    { "crt",       "CRT",       "Old monitor power-on, flickering tubes.",   kIntroCRT,       kEnterFlicker, kBackScan,   1.0f },
    { "breach",    "Breach",    "Target lock, hex streams, hard cuts.",      kIntroBreach,    kEnterShift,   kBackStatic, 1.15f },
    { "mainframe", "Mainframe", "Boot log over an endless grid.",            kIntroTerminal,  kEnterStep,    kBackWire,   1.0f },
    { "corrupted", "Corrupted", "Broken signal, everywhere.",                kIntroGlitch,    kEnterFlicker, kBackStatic, 1.25f },
    { "heartbeat", "Heartbeat", "The logo pulses, things pop in.",           kIntroPulse,     kEnterPop,     kBackDrift,  1.0f },
    { "synth",     "Synthwave", "Retro horizon, a slow rise.",               kIntroPulse,     kEnterRise,    kBackWire,   0.9f },
    { "stardust",  "Stardust",  "Slow rise through drifting stars.",         kIntroFade,      kEnterRise,    kBackStars,  0.8f },
    { "aurora",    "Aurora",    "Northern lights, gentle drops.",            kIntroFade,      kEnterDrop,    kBackAurora, 0.9f },
    { "snappy",    "Snappy",    "Everything, twice as fast.",                kIntroFade,      kEnterPop,     kBackDrift,  1.8f },
};
static const int kMotionSetCount = (int)(sizeof kMotionSets / sizeof kMotionSets[0]);

static MotionCfg g_mo;   // UI thread's copy

static float MSpeed() { return std::clamp(g_mo.speed, 0.4f, 2.5f); }
static float MHash(float x) { float s = std::sin(x * 12.9898f) * 43758.5453f; return s - std::floor(s); }   // 0..1

// How an element enters. t: seconds since its screen/page started; d: delay; dur: length;
// dist: travel in pixels (sign = direction); alongX: the original slide is sideways.
struct Ent { float a = 1, dx = 0, dy = 0; };
static Ent EnterWith(int style, float speed, float t, float d, float dur, float dist, bool alongX = false) {
    Ent e;
    float u = (t * speed - d) / dur;
    switch (style) {
        case kEnterSlide: { float k = EaseOut(u); e.a = k; (alongX ? e.dx : e.dy) = (1 - k) * dist; break; }
        case kEnterRise:  { float k = EaseOut(u * 0.8f); e.a = EaseOut(u * 1.2f); e.dy = (1 - k) * std::fabs(dist) * 2.4f; break; }
        case kEnterPop:   { float k = EaseOutBack(u * 1.15f); e.a = Clamp01(u * 2.5f); e.dy = (1 - k) * std::fabs(dist) * 1.3f; break; }
        case kEnterFade:  { float k = Clamp01(u); e.a = k * k * (3 - 2 * k); break; }
        case kEnterGlitch: {
            float k = Clamp01(u * 0.9f);
            if (k >= 1.f) break;
            float step = std::floor(t * 28.f) + d * 97.f;
            e.a = MHash(step + 1.3f) > 0.3f + 0.4f * (1 - k) ? std::min(1.f, 0.35f + k) : 0.12f * k;
            float j = (1 - k) * (1 - k);
            e.dx = (MHash(step) - 0.5f) * 2.f * std::fabs(dist) * 2.2f * j;
            break;
        }
        case kEnterDrop:  { float k = EaseOutBack(u); e.a = Clamp01(u * 2.f); e.dy = -(1 - k) * std::fabs(dist) * 1.8f; break; }
        case kEnterEmerge: {   // slowly surfaces out of the black
            float k = Clamp01(u * 0.6f); k = k * k * (3 - 2 * k);
            e.a = k * k; e.dy = (1 - k) * 4 * S;
            break;
        }
        case kEnterStep: {     // terminal: arrives in four hard steps
            float q = std::floor(Clamp01(u * 1.1f) * 4.f) / 4.f;
            e.a = q <= 0 ? 0.f : std::min(1.f, q + 0.25f);
            e.dx = -(1 - q) * std::fabs(dist) * 1.4f;
            break;
        }
        case kEnterFlicker: {  // like a tube light catching
            if (u >= 1.f) break;
            float h = MHash(std::floor(t * speed * 30.f) * 1.31f + d * 57.f);
            e.a = u < 0.3f ? (h > 0.65f ? 0.85f : 0.f) : u < 0.65f ? (h > 0.3f ? 1.f : 0.12f) : (h > 0.08f ? 1.f : 0.45f);
            break;
        }
        case kEnterShift: {    // snaps in with three hard sideways jumps
            float k = Clamp01(u * 1.3f);
            const float off[4] = { 2.6f, -1.3f, 0.45f, 0.f }, al[4] = { 0.45f, 0.75f, 1.f, 1.f };
            int st = std::min(3, (int)(k * 3.f));
            e.dx = off[st] * std::fabs(dist); e.a = k <= 0 ? 0.f : al[st];
            break;
        }
        default: break;   // instant
    }
    if (u <= 0 && style != kEnterInstant) e.a = 0;
    return e;
}
static Ent Enter(float t, float d, float dur, float dist, bool alongX = false) { return EnterWith(g_mo.enter, MSpeed(), t, d, dur, dist, alongX); }
// The start menu is small and the first thing you see: glitchy entrances (Glitch, Flicker, Shift)
// look broken there, so it uses a clean fade instead. Pages and cards keep the set's own style.
static Ent StartEnter(float t, float d, float dur, float dist, bool alongX = false) {
    int st = g_mo.enter;
    if (st == kEnterGlitch || st == kEnterFlicker || st == kEnterShift) st = kEnterFade;
    return EnterWith(st, MSpeed(), t, d, dur, dist, alongX);
}
static int AlphaI(float a, int full = 255) { return (int)(full * Clamp01(a)); }

// ---- backgrounds
static const char kGlyphs[] = "0123456789ABCDEF<>/=+*#$%&?";
static char Glyph(float seed) { return kGlyphs[(int)(MHash(seed) * (sizeof kGlyphs - 1)) % (int)(sizeof kGlyphs - 1)]; }

// TV static: random specks, new every frame (frame = floor(t * 24))
static void StaticNoise(ImDrawList* dl, ImVec2 a, ImVec2 b, float density, int maxAlpha, int frame) {
    ImVec2 sz(b.x - a.x, b.y - a.y);
    int n = std::clamp((int)(sz.x * sz.y / (S * S) * density), 10, 2500);
    for (int i = 0; i < n; ++i) {
        float x = a.x + MHash(frame * 0.731f + i * 1.917f) * sz.x, y = a.y + MHash(frame * 1.37f + i * 0.613f) * sz.y;
        float w = (1 + (int)(MHash(i * 3.1f + frame) * 2.f)) * S;
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + w), IM_COL32(255, 255, 255, (int)(maxAlpha * MHash(i * 7.7f + frame * 0.5f))));
    }
}

static void BackdropWith(ImDrawList* dl, ImVec2 a, ImVec2 b, int style, float speed) {
    float t = (float)ImGui::GetTime() * speed;
    ImVec2 sz(b.x - a.x, b.y - a.y);
    if (style == kBackVoid) { dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, 255)); return; }
    auto corner = [&](float phase, float amp) {
        float k = style == kBackStill ? 0.5f + 0.5f * std::sin(phase) : 0.5f + 0.5f * std::sin(t * 0.32f + phase);
        int v = (int)(5 + amp * k);
        return IM_COL32(v, v, v + 2, 255);
    };
    float amp = style == kBackStars || style == kBackGrid || style == kBackScan || style == kBackRain || style == kBackStatic || style == kBackWire ? 12.f : 26.f;
    dl->AddRectFilledMultiColor(a, b, corner(0.f, amp), corner(1.7f, amp), corner(3.4f, amp), corner(5.1f, amp));
    dl->PushClipRect(a, b, true);
    auto blob = [&](float sx, float sy, float px, float py, float rad, int alpha) {
        ImVec2 c(a.x + sz.x * (0.5f + 0.38f * std::sin(t * sx + px)), a.y + sz.y * (0.5f + 0.34f * std::cos(t * sy + py)));
        RadialGlow(dl, c, std::max(sz.x, sz.y) * rad, alpha);
    };
    switch (style) {
        case kBackDrift:
            blob(0.11f, 0.13f, 0.f, 1.f, 0.55f, 34);
            blob(0.07f, 0.09f, 2.5f, 4.f, 0.40f, 22);
            break;
        case kBackStill:
            RadialGlow(dl, ImVec2(a.x + sz.x * 0.3f, a.y + sz.y * 0.25f), std::max(sz.x, sz.y) * 0.6f, 26);
            break;
        case kBackStars: {
            blob(0.05f, 0.06f, 1.f, 2.f, 0.5f, 16);
            int n = std::clamp((int)(sz.x * sz.y / (9000 * S * S)), 12, 90);
            float span = sz.y + 20 * S;
            for (int i = 0; i < n; ++i) {
                float sp = (4 + 12 * MHash(i * 3.1f)) * S;
                float x = a.x + MHash(i * 1.7f) * sz.x + std::sin(t * 0.3f + i) * 4 * S;
                float y = a.y + std::fmod(MHash(i * 2.3f) * span - t * sp + span * 50, span) - 10 * S;
                float tw = 0.3f + 0.7f * (0.5f + 0.5f * std::sin(t * (1.2f + 2.f * MHash(i * 4.4f)) + i));
                float r = (0.6f + 1.2f * MHash(i * 5.9f)) * S;
                dl->AddCircleFilled(ImVec2(x, y), r, IM_COL32(255, 255, 255, (int)(110 * tw)), 8);
                if (r > 1.4f * S) dl->AddCircleFilled(ImVec2(x, y), r * 3.f, IM_COL32(255, 255, 255, (int)(10 * tw)), 12);
            }
            break;
        }
        case kBackAurora: {   // three soft ribbons of light, waving; drawn as one smooth strip each
            const int N = 64;
            const ImVec2 uv = dl->_Data->TexUvWhitePixel;
            for (int band = 0; band < 3; ++band) {
                float cy = a.y + sz.y * (0.22f + 0.2f * band) + std::sin(t * 0.17f + band * 2.f) * sz.y * 0.06f;
                float hgt = sz.y * (0.16f + 0.05f * band);
                float wgt = band == 1 ? 1.f : 0.7f;
                dl->PrimReserve(N * 12, (N + 1) * 3);
                unsigned base = dl->_VtxCurrentIdx;
                for (int i = 0; i <= N; ++i) {
                    float x = a.x + sz.x * i / N;
                    float wave = std::sin(x / sz.x * 6.28f * (1.2f + band * 0.4f) + t * (0.35f + band * 0.12f) + band);
                    float wave2 = 0.5f + 0.5f * std::sin(x / sz.x * 6.28f * 2.7f - t * 0.23f + band * 3.f);
                    float yc = cy + wave * hgt * 0.35f, hh = hgt * (0.55f + 0.45f * wave2);
                    int al = (int)((16 + 16 * wave2) * wgt);
                    dl->PrimWriteVtx(ImVec2(x, yc - hh), uv, IM_COL32(255, 255, 255, 0));
                    dl->PrimWriteVtx(ImVec2(x, yc), uv, IM_COL32(255, 255, 255, al));
                    dl->PrimWriteVtx(ImVec2(x, yc + hh * 0.5f), uv, IM_COL32(255, 255, 255, 0));
                }
                for (int i = 0; i < N; ++i) {
                    unsigned p0 = base + i * 3, p1 = p0 + 3;
                    for (int k = 0; k < 2; ++k) {
                        dl->PrimWriteIdx((ImDrawIdx)(p0 + k)); dl->PrimWriteIdx((ImDrawIdx)(p1 + k)); dl->PrimWriteIdx((ImDrawIdx)(p1 + k + 1));
                        dl->PrimWriteIdx((ImDrawIdx)(p0 + k)); dl->PrimWriteIdx((ImDrawIdx)(p1 + k + 1)); dl->PrimWriteIdx((ImDrawIdx)(p0 + k + 1));
                    }
                }
            }
            break;
        }
        case kBackScan: {
            blob(0.11f, 0.13f, 0.f, 1.f, 0.5f, 22);
            for (float y = a.y; y < b.y; y += 3 * S) dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), IM_COL32(0, 0, 0, 40), 1.f);
            float period = 6.f, k = std::fmod(t, period) / period;
            float y = a.y - 80 * S + (sz.y + 160 * S) * k, h = 70 * S;
            dl->AddRectFilledMultiColor(ImVec2(a.x, y - h), ImVec2(b.x, y), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 12), IM_COL32(255, 255, 255, 12));
            dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), IM_COL32(255, 255, 255, 22), 1.f);
            break;
        }
        case kBackGrid: {
            float g = 26 * S;
            ImVec2 c(a.x + sz.x * 0.5f, a.y + sz.y * 0.5f);
            float maxR = std::hypot(sz.x, sz.y) * 0.6f, ring = std::fmod(t * 120 * S, maxR + 200 * S);
            for (float y = a.y + std::fmod(sz.y * 0.5f, g); y < b.y; y += g)
                for (float x = a.x + std::fmod(sz.x * 0.5f, g); x < b.x; x += g) {
                    float d = std::hypot(x - c.x, y - c.y);
                    float near_ = std::exp(-std::pow((d - ring) / (40 * S), 2.f));
                    float fade = 1.f - Clamp01(d / maxR) * 0.6f;
                    dl->AddCircleFilled(ImVec2(x, y), (0.9f + 0.9f * near_) * S, IM_COL32(255, 255, 255, (int)((22 + 80 * near_) * fade)), 6);
                }
            break;
        }
        case kBackRain: {   // columns of code falling, a bright head and a fading tail
            float fsz = F.tiny->LegacySize * 0.9f * S, lh = fsz * 1.15f, cwid = fsz * 1.1f;
            int cols = (int)(sz.x / cwid) + 1;
            for (int i = 0; i < cols; ++i) {
                float seed = i * 3.77f;
                if (MHash(seed + 0.5f) < 0.35f) continue;   // gaps between streams
                float sp = (50 + 110 * MHash(seed)) * S, len = 6 + 14 * MHash(seed + 2.f);
                float span = sz.y + len * lh;
                float head = std::fmod(MHash(seed + 1.f) * span + t * sp, span);
                int hr = (int)(head / lh);
                for (int k = 0; k < (int)len; ++k) {
                    int row = hr - k;
                    float y = a.y + row * lh;
                    if (y < a.y - lh || y > b.y) continue;
                    char ch[2] = { Glyph(i * 13.1f + row * 7.3f + std::floor(t * (2 + 6 * MHash(row + seed)))), 0 };
                    int al = k == 0 ? 150 : (int)(70 * (1.f - (float)k / len));
                    dl->AddText(F.tiny, fsz, ImVec2(a.x + i * cwid, y), IM_COL32(255, 255, 255, al), ch);
                }
            }
            break;
        }
        case kBackStatic: {
            int frame = (int)(t * 24.f);
            StaticNoise(dl, a, b, 0.0035f, 38, frame);
            float cyc = std::fmod(t, 2.7f);   // now and then a torn band rolls through
            if (cyc < 0.18f) {
                float y = a.y + MHash(std::floor(t / 2.7f) * 9.1f) * sz.y, h = (14 + 30 * MHash(std::floor(t / 2.7f))) * S;
                dl->AddRectFilled(ImVec2(a.x, y), ImVec2(b.x, y + h), IM_COL32(255, 255, 255, 10));
                StaticNoise(dl, ImVec2(a.x, y), ImVec2(b.x, y + h), 0.05f, 90, frame + 7);
            }
            for (float y = a.y; y < b.y; y += 3 * S) dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), IM_COL32(0, 0, 0, 30), 1.f);
            break;
        }
        case kBackWire: {   // a grid floor running to the horizon
            float hz = a.y + sz.y * 0.52f, cx = a.x + sz.x * 0.5f;
            RadialGlow(dl, ImVec2(cx, hz), sz.x * 0.45f, 26);
            dl->AddLine(ImVec2(a.x, hz), ImVec2(b.x, hz), IM_COL32(255, 255, 255, 70), 1.2f * S);
            float depth = b.y - hz;
            int lines = 14; float scroll = std::fmod(t * 0.45f, 1.f);
            for (int k = 0; k < lines; ++k) {
                float d = (k + scroll) / lines;
                float y = hz + depth * d * d;
                dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), IM_COL32(255, 255, 255, (int)(10 + 55 * d)), 1.f);
            }
            int vl = 22; float spread = sz.x * 2.4f;
            for (int j = 0; j <= vl; ++j) {
                float f = (float)j / vl - 0.5f;
                dl->AddLine(ImVec2(cx + f * sz.x * 0.08f, hz), ImVec2(cx + f * spread, b.y), IM_COL32(255, 255, 255, 34), 1.f);
            }
            for (int s2 = 0; s2 < 18; ++s2) {   // a few stars over the horizon
                float x = a.x + MHash(s2 * 4.1f) * sz.x, y = a.y + MHash(s2 * 2.9f) * (hz - a.y) * 0.9f;
                float tw = 0.4f + 0.6f * (0.5f + 0.5f * std::sin(t * 1.5f + s2));
                dl->AddCircleFilled(ImVec2(x, y), 0.9f * S, IM_COL32(255, 255, 255, (int)(90 * tw)), 6);
            }
            break;
        }
    }
    dl->PopClipRect();
}
static void Backdrop(ImDrawList* dl, ImVec2 a, ImVec2 b) { BackdropWith(dl, a, b, g_mo.backdrop, MSpeed()); }

void ApplyMotion(const MotionCfg& m) {
    g_mo = m;
    for (auto& s : kMotionSets) if (m.set == s.id) { g_mo.intro = s.intro; g_mo.enter = s.enter; g_mo.backdrop = s.back; g_mo.speed = s.speed; }
    g_mo.intro = std::clamp(g_mo.intro, 0, kIntroCount - 1);
    g_mo.enter = std::clamp(g_mo.enter, 0, kEnterCount - 1);
    g_mo.backdrop = std::clamp(g_mo.backdrop, 0, kBackCount - 1);
}
