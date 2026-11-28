#include "Mods.h"
#include "Util.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <objidl.h>
#include <shlwapi.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>

using namespace Gdiplus;
using nlohmann::json;

namespace mods {

// ------------------------------------------------------------------ helpers
struct Gdip {
    ULONG_PTR tok = 0;
    Gdip() { GdiplusStartupInput i; GdiplusStartup(&tok, &i, nullptr); }
    ~Gdip() { GdiplusShutdown(tok); }
};

fs::path UserDir() { return util::AppDir() / L"Mods"; }
static fs::path UserCursors() { return UserDir() / L"Cursors"; }
static fs::path UserFonts() { return UserDir() / L"Fonts"; }

static Color C(uint32_t rgb, int a = 255) { return Color((BYTE)a, (BYTE)(rgb >> 16), (BYTE)(rgb >> 8), (BYTE)rgb); }

static void Poly(GraphicsPath& p, std::initializer_list<PointF> pts, float s, PointF o) {
    std::vector<PointF> v;
    for (auto q : pts) v.emplace_back(o.X + q.X * s, o.Y + q.Y * s);
    p.AddPolygon(v.data(), (INT)v.size());
}

// Classic arrow, tip at `o`. Units are pixels at 64x64.
static void Arrow(GraphicsPath& p, PointF o, float s = 1.f) {
    Poly(p, { {0, 0}, {0, 17.5f}, {4.3f, 13.6f}, {7.2f, 20.2f}, {10.1f, 19.0f}, {7.3f, 12.5f}, {12.6f, 12.5f} }, s, o);
}

static void FillStroke(Graphics& g, GraphicsPath& p, const Color& fill, const Color& line, float w) {
    if (w > 0) { Pen pen(line, w); pen.SetLineJoin(LineJoinRound); g.DrawPath(&pen, &p); }
    SolidBrush b(fill); g.FillPath(&b, &p);
}

static void Shadow(Graphics& g, GraphicsPath& p, float dx = 0.8f, float dy = 1.4f, int a = 70) {
    GraphicsPath* q = p.Clone();
    Matrix m; m.Translate(dx, dy); q->Transform(&m);
    Pen pen(Color((BYTE)a, 0, 0, 0), 3.f); pen.SetLineJoin(LineJoinRound);
    g.DrawPath(&pen, q);
    SolidBrush b(Color((BYTE)a, 0, 0, 0)); g.FillPath(&b, q);
    delete q;
}

static void Heart(GraphicsPath& p, PointF c, float r) {
    // two arcs + a point, centred on c, roughly 2r wide
    p.StartFigure();
    p.AddBezier(c.X, c.Y + r * 0.95f, c.X - r * 1.25f, c.Y + r * 0.05f, c.X - r * 1.05f, c.Y - r * 1.05f, c.X, c.Y - r * 0.35f);
    p.AddBezier(c.X, c.Y - r * 0.35f, c.X + r * 1.05f, c.Y - r * 1.05f, c.X + r * 1.25f, c.Y + r * 0.05f, c.X, c.Y + r * 0.95f);
    p.CloseFigure();
}

static void Star(GraphicsPath& p, PointF c, float r, int points = 5, float inner = 0.45f, float rot = -90) {
    std::vector<PointF> v;
    for (int i = 0; i < points * 2; ++i) {
        float a = (rot + i * 180.f / points) * 3.14159265f / 180.f;
        float rr = (i % 2) ? r * inner : r;
        v.emplace_back(c.X + std::cos(a) * rr, c.Y + std::sin(a) * rr);
    }
    p.AddPolygon(v.data(), (INT)v.size());
}

static void Sparkle(Graphics& g, PointF c, float r, const Color& col) {
    GraphicsPath p; Star(p, c, r, 4, 0.28f, -90);
    SolidBrush b(col); g.FillPath(&b, &p);
}

// ------------------------------------------------------------------ built-in cursors
struct Builtin {
    const char* id; const char* name; const char* group;
    bool centered;
    uint32_t accent;
    std::function<void(Graphics&, PointF)> draw;   // hotspot at the given point
};

static const std::vector<Builtin>& Builtins() {
    static const std::vector<Builtin> k = {
        // ---------------- Neutral
        { "classic", "Classic", "Neutral", false, 0xFFFFFF, [](Graphics& g, PointF o) {
            GraphicsPath p; Arrow(p, o, 1.1f); Shadow(g, p, 0.6f, 1.2f, 50); FillStroke(g, p, C(0xFFFFFF), C(0x000000), 1.8f); } },
        { "midnight", "Midnight", "Neutral", false, 0xFFFFFF, [](Graphics& g, PointF o) {
            GraphicsPath p; Arrow(p, o, 1.1f); Shadow(g, p, 0.6f, 1.2f, 60); FillStroke(g, p, C(0x121214), C(0xFFFFFF), 1.8f); } },
        { "slim", "Slim", "Neutral", false, 0xFFFFFF, [](Graphics& g, PointF o) {
            GraphicsPath p; Arrow(p, o, 1.05f);
            Pen halo(C(0x000000, 150), 3.6f); halo.SetLineJoin(LineJoinRound); g.DrawPath(&halo, &p);
            Pen pen(C(0xFFFFFF), 1.5f); pen.SetLineJoin(LineJoinRound); g.DrawPath(&pen, &p); } },
        { "glass", "Glass", "Neutral", false, 0xFFFFFF, [](Graphics& g, PointF o) {
            GraphicsPath p; Arrow(p, o, 1.15f); Shadow(g, p, 0.5f, 1.4f, 40);
            LinearGradientBrush lb(PointF(o.X, o.Y), PointF(o.X + 10, o.Y + 22), C(0xFFFFFF, 210), C(0xFFFFFF, 90));
            Pen pen(C(0xFFFFFF, 240), 1.4f); pen.SetLineJoin(LineJoinRound); g.DrawPath(&pen, &p); g.FillPath(&lb, &p); } },
        { "dot", "Dot", "Neutral", true, 0xFFFFFF, [](Graphics& g, PointF o) {
            SolidBrush sh(C(0x000000, 70)); g.FillEllipse(&sh, o.X - 5.5f, o.Y - 4.5f, 11.f, 11.f);
            SolidBrush rim(C(0x000000, 220)); g.FillEllipse(&rim, o.X - 5.f, o.Y - 5.f, 10.f, 10.f);
            SolidBrush b(C(0xFFFFFF)); g.FillEllipse(&b, o.X - 3.6f, o.Y - 3.6f, 7.2f, 7.2f); } },
        { "ring", "Ring", "Neutral", true, 0xFFFFFF, [](Graphics& g, PointF o) {
            Pen out(C(0x000000, 200), 4.f); g.DrawEllipse(&out, o.X - 8, o.Y - 8, 16.f, 16.f);
            Pen in(C(0xFFFFFF), 2.f); g.DrawEllipse(&in, o.X - 8, o.Y - 8, 16.f, 16.f);
            SolidBrush rim(C(0x000000, 200)); g.FillEllipse(&rim, o.X - 2.4f, o.Y - 2.4f, 4.8f, 4.8f);
            SolidBrush d(C(0xFFFFFF)); g.FillEllipse(&d, o.X - 1.5f, o.Y - 1.5f, 3.f, 3.f); } },

        // ---------------- Cutecore
        { "sakura", "Sakura arrow", "Cutecore", false, 0xFF7FBF, [](Graphics& g, PointF o) {
            GraphicsPath p; Arrow(p, o, 1.15f); Shadow(g, p, 0.5f, 1.2f, 40);
            Pen outer(C(0xE0559A), 4.f); outer.SetLineJoin(LineJoinRound); g.DrawPath(&outer, &p);
            Pen white(C(0xFFFFFF), 2.2f); white.SetLineJoin(LineJoinRound); g.DrawPath(&white, &p);
            LinearGradientBrush lb(PointF(o.X, o.Y), PointF(o.X + 12, o.Y + 22), C(0xFFD3EA), C(0xFF8CC6)); g.FillPath(&lb, &p);
            GraphicsPath h; Heart(h, PointF(o.X + 13.5f, o.Y + 20.5f), 4.2f);
            Pen hw(C(0xFFFFFF), 1.6f); g.DrawPath(&hw, &h); SolidBrush hb(C(0xFF4FA3)); g.FillPath(&hb, &h); } },
        { "heart", "Heart", "Cutecore", true, 0xFF7FBF, [](Graphics& g, PointF o) {
            GraphicsPath h; Heart(h, o, 9.f);
            Shadow(g, h, 0.4f, 1.2f, 45);
            Pen w(C(0xFFFFFF), 2.6f); w.SetLineJoin(LineJoinRound); g.DrawPath(&w, &h);
            LinearGradientBrush lb(PointF(o.X - 9, o.Y - 9), PointF(o.X + 9, o.Y + 9), C(0xFFB3DB), C(0xFF5FAE)); g.FillPath(&lb, &h);
            SolidBrush hl(C(0xFFFFFF, 200)); g.FillEllipse(&hl, o.X - 6.f, o.Y - 5.f, 3.6f, 2.6f); } },
        { "wand", "Star wand", "Cutecore", true, 0xFFE27A, [](Graphics& g, PointF o) {
            Pen stick(C(0xFFFFFF), 4.2f); stick.SetStartCap(LineCapRound); stick.SetEndCap(LineCapRound);
            g.DrawLine(&stick, o.X + 3, o.Y + 3, o.X + 15, o.Y + 15);
            Pen stickIn(C(0xFF9ACD), 2.2f); stickIn.SetStartCap(LineCapRound); stickIn.SetEndCap(LineCapRound);
            g.DrawLine(&stickIn, o.X + 3, o.Y + 3, o.X + 15, o.Y + 15);
            GraphicsPath s; Star(s, o, 8.5f, 5, 0.48f);
            Pen w(C(0xFFFFFF), 2.2f); w.SetLineJoin(LineJoinRound); g.DrawPath(&w, &s);
            LinearGradientBrush lb(PointF(o.X - 8, o.Y - 8), PointF(o.X + 8, o.Y + 8), C(0xFFF3B0), C(0xFFC94D)); g.FillPath(&lb, &s);
            Sparkle(g, PointF(o.X + 11, o.Y - 8), 3.2f, C(0xFFFFFF)); Sparkle(g, PointF(o.X - 10, o.Y + 9), 2.4f, C(0xFFC2E2)); } },
        { "bow", "Ribbon bow", "Cutecore", true, 0xFF7FBF, [](Graphics& g, PointF o) {
            GraphicsPath p;
            p.AddBezier(o.X, o.Y, o.X - 6, o.Y - 9, o.X - 13, o.Y - 6, o.X - 12, o.Y);
            p.AddBezier(o.X - 12, o.Y, o.X - 13, o.Y + 6, o.X - 6, o.Y + 9, o.X, o.Y); p.CloseFigure();
            p.StartFigure();
            p.AddBezier(o.X, o.Y, o.X + 6, o.Y - 9, o.X + 13, o.Y - 6, o.X + 12, o.Y);
            p.AddBezier(o.X + 12, o.Y, o.X + 13, o.Y + 6, o.X + 6, o.Y + 9, o.X, o.Y); p.CloseFigure();
            GraphicsPath tails;
            Poly(tails, { {-1.5f, 1}, {-6, 12}, {-3, 11}, {-1.5f, 13}, {0.5f, 2} }, 1.f, o);
            Poly(tails, { {1.5f, 1}, {6, 12}, {3, 11}, {1.5f, 13}, {-0.5f, 2} }, 1.f, o);
            Shadow(g, p, 0.4f, 1.2f, 40);
            Pen w(C(0xFFFFFF), 2.4f); w.SetLineJoin(LineJoinRound);
            g.DrawPath(&w, &tails); SolidBrush tb(C(0xF06AAE)); g.FillPath(&tb, &tails);
            g.DrawPath(&w, &p);
            LinearGradientBrush lb(PointF(o.X, o.Y - 8), PointF(o.X, o.Y + 8), C(0xFFC4E1), C(0xFF7DBE)); g.FillPath(&lb, &p);
            SolidBrush knot(C(0xE8559F)); g.FillEllipse(&knot, o.X - 3.2f, o.Y - 3.2f, 6.4f, 6.4f);
            Pen kw(C(0xFFFFFF), 1.3f); g.DrawEllipse(&kw, o.X - 3.2f, o.Y - 3.2f, 6.4f, 6.4f); } },
        { "paw", "Kitty paw", "Cutecore", true, 0xFF7FBF, [](Graphics& g, PointF o) {
            auto blob = [&](float x, float y, float rx, float ry) {
                SolidBrush w(C(0xFFFFFF)); g.FillEllipse(&w, o.X + x - rx - 1.3f, o.Y + y - ry - 1.3f, (rx + 1.3f) * 2, (ry + 1.3f) * 2); };
            auto pad = [&](float x, float y, float rx, float ry, uint32_t col) {
                SolidBrush b(C(col)); g.FillEllipse(&b, o.X + x - rx, o.Y + y - ry, rx * 2, ry * 2); };
            SolidBrush sh(C(0x000000, 40)); g.FillEllipse(&sh, o.X - 7.f, o.Y - 0.5f, 14.f, 12.f);
            blob(0, 4, 6.5f, 5.5f); blob(-7.5f, -3, 2.8f, 3.4f); blob(-2.6f, -7.5f, 2.8f, 3.4f); blob(2.6f, -7.5f, 2.8f, 3.4f); blob(7.5f, -3, 2.8f, 3.4f);
            pad(0, 4, 6.5f, 5.5f, 0xFF8CC6); pad(-7.5f, -3, 2.8f, 3.4f, 0xFFB3DA); pad(-2.6f, -7.5f, 2.8f, 3.4f, 0xFFB3DA);
            pad(2.6f, -7.5f, 2.8f, 3.4f, 0xFFB3DA); pad(7.5f, -3, 2.8f, 3.4f, 0xFFB3DA); } },
        { "lilac", "Lilac sparkle", "Cutecore", false, 0xCDB4FF, [](Graphics& g, PointF o) {
            GraphicsPath p; Arrow(p, o, 1.15f); Shadow(g, p, 0.5f, 1.2f, 40);
            Pen outer(C(0x9C7BEA), 4.f); outer.SetLineJoin(LineJoinRound); g.DrawPath(&outer, &p);
            Pen white(C(0xFFFFFF), 2.2f); white.SetLineJoin(LineJoinRound); g.DrawPath(&white, &p);
            LinearGradientBrush lb(PointF(o.X, o.Y), PointF(o.X + 12, o.Y + 22), C(0xF1E8FF), C(0xC9B0FF)); g.FillPath(&lb, &p);
            Sparkle(g, PointF(o.X + 14, o.Y + 4), 3.6f, C(0xFFFFFF)); Sparkle(g, PointF(o.X + 14, o.Y + 4), 2.2f, C(0xB89CFF));
            Sparkle(g, PointF(o.X + 17, o.Y + 13), 2.4f, C(0xFFC2E2)); } },

        // ---------------- Dark
        { "obsidian", "Obsidian", "Dark", false, 0xE0203A, [](Graphics& g, PointF o) {
            GraphicsPath p; Arrow(p, o, 1.12f);
            Pen glow(C(0xE0203A, 70), 5.f); glow.SetLineJoin(LineJoinRound); g.DrawPath(&glow, &p);
            FillStroke(g, p, C(0x0A0A0C), C(0xE0203A), 1.8f); } },
        { "crimson", "Crimson", "Dark", false, 0x9E0F24, [](Graphics& g, PointF o) {
            GraphicsPath p; Arrow(p, o, 1.12f); Shadow(g, p, 0.6f, 1.3f, 70);
            Pen pen(C(0x000000), 2.f); pen.SetLineJoin(LineJoinRound); g.DrawPath(&pen, &p);
            LinearGradientBrush lb(PointF(o.X, o.Y), PointF(o.X + 10, o.Y + 22), C(0xE2324C), C(0x6E0716)); g.FillPath(&lb, &p); } },
        { "cross", "Gothic cross", "Dark", true, 0xB8B8C8, [](Graphics& g, PointF o) {
            GraphicsPath p;
            Poly(p, { {-1.8f, -11}, {1.8f, -11}, {1.8f, -5}, {7, -5}, {7, -1.6f}, {1.8f, -1.6f}, {1.8f, 12}, {-1.8f, 12},
                      {-1.8f, -1.6f}, {-7, -1.6f}, {-7, -5}, {-1.8f, -5} }, 1.f, PointF(o.X, o.Y + 3.3f));
            Shadow(g, p, 0.5f, 1.2f, 60);
            FillStroke(g, p, C(0x0C0C0E), C(0xD8D8E2), 1.6f);
            SolidBrush gem(C(0xB0142A)); g.FillEllipse(&gem, o.X - 1.6f, o.Y - 1.6f, 3.2f, 3.2f); } },
        { "bat", "Bat", "Dark", true, 0x8A5CFF, [](Graphics& g, PointF o) {
            GraphicsPath p;
            Poly(p, { {0, -3}, {2, -6}, {3, -2.5f}, {7, -6}, {13, -4}, {11, 0}, {9.5f, 4}, {7, 2.2f}, {4.5f, 5}, {2.5f, 2.5f}, {0, 6},
                      {-2.5f, 2.5f}, {-4.5f, 5}, {-7, 2.2f}, {-9.5f, 4}, {-11, 0}, {-13, -4}, {-7, -6}, {-3, -2.5f}, {-2, -6} }, 1.15f, o);
            Pen glow(C(0x8A5CFF, 90), 4.f); glow.SetLineJoin(LineJoinRound); g.DrawPath(&glow, &p);
            FillStroke(g, p, C(0x0B0910), C(0xB79BFF), 1.2f);
            SolidBrush eye(C(0xE0203A)); g.FillEllipse(&eye, o.X - 2.4f, o.Y - 2.6f, 1.6f, 1.6f); g.FillEllipse(&eye, o.X + 0.8f, o.Y - 2.6f, 1.6f, 1.6f); } },
        { "dagger", "Dagger", "Dark", false, 0xC8CCD6, [](Graphics& g, PointF o) {
            GraphicsPath blade; Poly(blade, { {0, 0}, {11.5f, 8}, {9.5f, 9.5f}, {8, 11.5f} }, 1.f, o);
            GraphicsPath guard; Poly(guard, { {7.5f, 13.8f}, {13.8f, 7.5f}, {15.4f, 9.1f}, {9.1f, 15.4f} }, 1.f, o);
            Shadow(g, blade, 0.5f, 1.2f, 60);
            LinearGradientBrush bb(PointF(o.X, o.Y), PointF(o.X + 10, o.Y + 10), C(0xF4F6FA), C(0x7C8090));
            Pen bo(C(0x000000), 1.6f); bo.SetLineJoin(LineJoinRound); g.DrawPath(&bo, &blade); g.FillPath(&bb, &blade);
            Pen handle(C(0x000000), 4.6f); handle.SetEndCap(LineCapRound); g.DrawLine(&handle, o.X + 11.5f, o.Y + 11.5f, o.X + 18.5f, o.Y + 18.5f);
            Pen handleIn(C(0x3A1018), 2.6f); handleIn.SetEndCap(LineCapRound); g.DrawLine(&handleIn, o.X + 11.5f, o.Y + 11.5f, o.X + 18.5f, o.Y + 18.5f);
            FillStroke(g, guard, C(0x2A2A30), C(0x000000), 1.2f);
            SolidBrush gem(C(0xC0182E)); g.FillEllipse(&gem, o.X + 18.f, o.Y + 18.f, 3.6f, 3.6f); } },
        { "void", "Void", "Dark", true, 0x8A5CFF, [](Graphics& g, PointF o) {
            for (int i = 4; i >= 1; --i) { Pen glow(C(0x7A3CFF, 26 * i), 1.5f + i * 1.6f); g.DrawEllipse(&glow, o.X - 8, o.Y - 8, 16.f, 16.f); }
            Pen ring(C(0x050507), 3.f); g.DrawEllipse(&ring, o.X - 8, o.Y - 8, 16.f, 16.f);
            Pen rim(C(0xB79BFF), 1.f); g.DrawEllipse(&rim, o.X - 9.5f, o.Y - 9.5f, 19.f, 19.f);
            SolidBrush d(C(0xC9B0FF)); g.FillEllipse(&d, o.X - 1.8f, o.Y - 1.8f, 3.6f, 3.6f); } },
    };
    return k;
}

static const Builtin* FindBuiltin(const std::string& id) {
    if (id.rfind("b:", 0) != 0) return nullptr;
    for (auto& b : Builtins()) if (id.substr(2) == b.id) return &b;
    return nullptr;
}

// Draws at 4x and scales down: crisp anti-aliased edges at 64 px.
static Bitmap* RenderBuiltin(const Builtin& b, bool pointer) {
    const int SS = 4;
    Bitmap big(64 * SS, 64 * SS, PixelFormat32bppPARGB);
    {
        Graphics g(&big);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.Clear(Color(0, 0, 0, 0));
        g.ScaleTransform((REAL)SS, (REAL)SS);
        if (pointer) {
            // "over something clickable": a touch bigger, with a sparkle in the style's colour
            g.TranslateTransform(32, 32); g.ScaleTransform(1.14f, 1.14f); g.TranslateTransform(-32, -32);
        }
        b.draw(g, PointF(32, 32));
        if (pointer) {
            g.ResetTransform(); g.ScaleTransform((REAL)SS, (REAL)SS);
            PointF at = b.centered ? PointF(32 + 12, 32 - 11) : PointF(32 + 16, 32 + 2);
            Sparkle(g, at, 4.4f, C(0x000000, 150));
            Sparkle(g, at, 3.4f, C(b.accent));
        }
    }
    Bitmap* out = new Bitmap(64, 64, PixelFormat32bppARGB);
    Graphics g(out);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g.Clear(Color(0, 0, 0, 0));
    g.DrawImage(&big, Rect(0, 0, 64, 64), 0, 0, 64 * SS, 64 * SS, UnitPixel);
    return out;
}

static Bitmap* RenderUser(const fs::path& file, bool centered, bool pointer) {
    Bitmap src(file.c_str());
    if (src.GetLastStatus() != Ok || !src.GetWidth()) return nullptr;
    Bitmap* out = new Bitmap(64, 64, PixelFormat32bppARGB);
    Graphics g(out);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g.Clear(Color(0, 0, 0, 0));
    float box = pointer ? 32.f : 28.f;
    float w = (float)src.GetWidth(), h = (float)src.GetHeight();
    float s = box / std::max(w, h);
    float dw = w * s, dh = h * s;
    float x = centered ? 32 - dw / 2 : 32, y = centered ? 32 - dh / 2 : 32;
    g.DrawImage(&src, RectF(x, y, dw, dh));
    return out;
}

static Bitmap* RenderCursor(const std::string& id, bool pointer, bool userCentered) {
    if (auto b = FindBuiltin(id)) return RenderBuiltin(*b, pointer);
    if (id.rfind("u:", 0) == 0) return RenderUser(UserCursors() / util::Widen(id.substr(2)), userCentered, pointer);
    return nullptr;
}

static bool PngClsid(CLSID& out) {
    UINT n = 0, size = 0;
    GetImageEncodersSize(&n, &size);
    if (!size) return false;
    std::vector<BYTE> buf(size);
    auto* enc = (ImageCodecInfo*)buf.data();
    GetImageEncoders(n, size, enc);
    for (UINT i = 0; i < n; ++i) if (wcscmp(enc[i].MimeType, L"image/png") == 0) { out = enc[i].Clsid; return true; }
    return false;
}

// ------------------------------------------------------------------ lists
std::vector<std::string> CursorGroups() { return { "Neutral", "Cutecore", "Dark", "Yours" }; }
std::vector<std::string> FontGroups() { return { "Clean", "Cute", "Dark", "Gaming", "Yours" }; }

struct FontRes { const char* name; const wchar_t* res; const char* group; };
static const FontRes kFonts[] = {
#include "ModsFonts.inl"
};

std::vector<Item> Cursors() {
    std::vector<Item> r;
    for (auto& b : Builtins()) r.push_back({ std::string("b:") + b.id, b.name, b.group, false });
    std::error_code ec;
    for (auto& e : fs::directory_iterator(UserCursors(), ec)) {
        if (!e.is_regular_file()) continue;
        std::string f = util::Narrow(e.path().filename().wstring());
        r.push_back({ "u:" + f, util::Narrow(e.path().stem().wstring()), "Yours", true });
    }
    return r;
}

std::vector<Item> Fonts() {
    std::vector<Item> r;
    for (auto& f : kFonts) r.push_back({ std::string("b:") + util::Narrow(f.res), f.name, f.group, false });
    std::error_code ec;
    for (auto& e : fs::directory_iterator(UserFonts(), ec)) {
        if (!e.is_regular_file()) continue;
        std::string f = util::Narrow(e.path().filename().wstring());
        r.push_back({ "u:" + f, util::Narrow(e.path().stem().wstring()), "Yours", true });
    }
    return r;
}

bool CursorPixels(const std::string& id, bool pointer, std::vector<uint8_t>& rgba) {
    Gdip gp;
    bool centered;
    { std::lock_guard lk(config::Mutex()); centered = config::Get().mods.userCursorCentered; }
    Bitmap* b = RenderCursor(id, pointer, centered);
    if (!b) return false;
    BitmapData d; Rect r(0, 0, 64, 64);
    bool ok = b->LockBits(&r, ImageLockModeRead, PixelFormat32bppARGB, &d) == Ok;
    if (ok) {
        rgba.resize(64 * 64 * 4);
        for (int y = 0; y < 64; ++y) {
            const uint8_t* s = (const uint8_t*)d.Scan0 + y * d.Stride;
            for (int x = 0; x < 64; ++x) {
                uint8_t* o = &rgba[(y * 64 + x) * 4];
                o[0] = s[x * 4 + 2]; o[1] = s[x * 4 + 1]; o[2] = s[x * 4 + 0]; o[3] = s[x * 4 + 3];
            }
        }
        b->UnlockBits(&d);
    }
    delete b;
    return ok;
}

bool FontBytes(const std::string& id, std::string& out) {
    if (id.rfind("b:", 0) == 0) {
        std::wstring res = util::Widen(id.substr(2));
        HRSRC r = FindResourceW(nullptr, res.c_str(), RT_RCDATA);
        if (!r) return false;
        HGLOBAL g = LoadResource(nullptr, r);
        if (!g) return false;
        out.assign((const char*)LockResource(g), SizeofResource(nullptr, r));
        return !out.empty();
    }
    if (id.rfind("u:", 0) == 0) return util::ReadFileBytes(UserFonts() / util::Widen(id.substr(2)), out);
    return false;
}

static std::wstring SafeName(const fs::path& p) {
    std::wstring n = p.filename().wstring();
    for (auto& c : n) if (wcschr(L"<>:\"/\\|?*", c)) c = L'_';
    return n;
}

bool AddCursor(const std::wstring& file, std::string& err) {
    Gdip gp;
    {
        Bitmap test(file.c_str());
        if (test.GetLastStatus() != Ok || !test.GetWidth()) { err = "That file isn't a picture Windows can open (use PNG, JPG, GIF, BMP or ICO)."; return false; }
    }
    util::MakeDirs(UserCursors());
    std::error_code ec;
    fs::copy_file(file, UserCursors() / SafeName(file), fs::copy_options::overwrite_existing, ec);
    if (ec) { err = "Couldn't copy it: " + ec.message(); return false; }
    return true;
}

bool AddFont(const std::wstring& file, std::string& err) {
    std::string bytes;
    if (!util::ReadFileBytes(file, bytes) || bytes.size() < 12) { err = "Couldn't read that file."; return false; }
    uint32_t tag; memcpy(&tag, bytes.data(), 4);
    if (tag != 0x00000100 && memcmp(bytes.data(), "OTTO", 4) != 0 && memcmp(bytes.data(), "true", 4) != 0) {
        err = "That isn't a TrueType or OpenType font (.ttf / .otf)."; return false;
    }
    util::MakeDirs(UserFonts());
    if (!util::WriteFileBytes(UserFonts() / SafeName(file), bytes)) { err = "Couldn't save it."; return false; }
    return true;
}

void Remove(const std::string& id) {
    if (id.rfind("u:", 0) != 0) return;
    std::error_code ec;
    fs::remove(UserCursors() / util::Widen(id.substr(2)), ec);
    fs::remove(UserFonts() / util::Widen(id.substr(2)), ec);
}

// ------------------------------------------------------------------ apply to the install
static fs::path BackupDir(const fs::path& versionDir) { return util::AppDir() / L"ModBackup" / versionDir.filename(); }

// Keeps Roblox's own copy of `rel` (once) so it can be put back later.
static void Backup(const fs::path& versionDir, const fs::path& rel) {
    fs::path src = versionDir / rel, dst = BackupDir(versionDir) / rel;
    std::error_code ec;
    if (fs::exists(dst, ec) || !fs::exists(src, ec)) return;
    fs::create_directories(dst.parent_path(), ec);
    fs::copy_file(src, dst, ec);
}

static void Restore(const fs::path& versionDir, const fs::path& rel) {
    fs::path bak = BackupDir(versionDir) / rel;
    std::error_code ec;
    if (!fs::exists(bak, ec)) return;
    fs::copy_file(bak, versionDir / rel, fs::copy_options::overwrite_existing, ec);
    if (!ec) fs::remove(bak, ec);
}

static const wchar_t* kCursorFiles[][2] = {   // file, pointer?
    { L"content/textures/Cursors/KeyboardMouse/ArrowFarCursor.png", L"0" },
    { L"content/textures/Cursors/KeyboardMouse/ArrowCursor.png", L"1" },
    { L"content/textures/ArrowFarCursor.png", L"0" },
    { L"content/textures/ArrowCursor.png", L"1" },
};

static void ApplyCursor(const fs::path& versionDir, const ModsCfg& m) {
    std::error_code ec;
    if (m.cursor.empty()) {
        for (auto& f : kCursorFiles) Restore(versionDir, f[0]);
        return;
    }
    Gdip gp;
    CLSID png;
    if (!PngClsid(png)) return;
    for (auto& f : kCursorFiles) {
        fs::path dst = versionDir / f[0];
        if (!fs::exists(dst.parent_path(), ec)) continue;
        Backup(versionDir, f[0]);
        Bitmap* b = RenderCursor(m.cursor, f[1][0] == L'1', m.userCursorCentered);
        if (!b) { util::Log("mods: cursor %s not found", m.cursor.c_str()); return; }
        if (b->Save(dst.c_str(), &png) != Ok) util::Log("mods: couldn't write %s", util::Narrow(dst.wstring()).c_str());
        delete b;
    }
    util::Log("mods: cursor %s applied", m.cursor.c_str());
}

static void ApplyFont(const fs::path& versionDir, const ModsCfg& m) {
    std::error_code ec;
    fs::path fam = versionDir / L"content" / L"fonts" / L"families";
    fs::path ours = versionDir / L"content" / L"fonts" / L"NoirstrapFont.ttf";
    if (!fs::exists(fam, ec)) return;
    if (m.font.empty()) {
        for (auto& e : fs::directory_iterator(BackupDir(versionDir) / L"content" / L"fonts" / L"families", ec))
            Restore(versionDir, fs::path(L"content/fonts/families") / e.path().filename());
        fs::remove(ours, ec);
        return;
    }
    std::string bytes;
    if (!FontBytes(m.font, bytes)) { util::Log("mods: font %s not found", m.font.c_str()); return; }
    if (!util::WriteFileBytes(ours, bytes)) { util::Log("mods: couldn't write the font"); return; }
    int n = 0;
    for (auto& e : fs::directory_iterator(fam, ec)) {
        if (e.path().extension() != L".json") continue;
        fs::path rel = fs::path(L"content/fonts/families") / e.path().filename();
        Backup(versionDir, rel);
        std::string s;
        if (!util::ReadFileBytes(BackupDir(versionDir) / rel, s) && !util::ReadFileBytes(e.path(), s)) continue;
        try {
            json j = json::parse(s);
            for (auto& f : j["faces"]) f["assetId"] = "rbxasset://fonts/NoirstrapFont.ttf";
            util::WriteFileBytes(e.path(), j.dump(1, '\t'));
            ++n;
        } catch (...) {}
    }
    util::Log("mods: font %s applied to %d families", m.font.c_str(), n);
}

void Apply(const fs::path& versionDir, const ModsCfg& m) {
    ApplyCursor(versionDir, m);
    ApplyFont(versionDir, m);
}

void PreviewSheet(const std::wstring& bmp) {
    Gdip gp;
    auto& b = Builtins();
    int cols = 6, rows = (int)((b.size() + cols - 1) / cols);
    const int cell = 96;
    Bitmap sheet(cols * cell * 2, rows * cell, PixelFormat32bppARGB);
    {
        Graphics g(&sheet);
        g.Clear(Color(255, 40, 120, 60));   // a "grass" colour like a game behind it
        SolidBrush dark(Color(255, 20, 20, 24));
        g.FillRectangle(&dark, cols * cell, 0, cols * cell, rows * cell);
        for (size_t i = 0; i < b.size(); ++i) {
            for (int v = 0; v < 2; ++v) {
                Bitmap* c = RenderBuiltin(b[i], v == 1);
                int x = (int)(i % cols) * cell + v * cols * cell, y = (int)(i / cols) * cell;
                g.DrawImage(c, x + (cell - 64) / 2, y + (cell - 64) / 2, 64, 64);
                Pen hs(Color(255, 255, 0, 0), 1); g.DrawLine(&hs, x + cell / 2 - 3, y + cell / 2, x + cell / 2 + 3, y + cell / 2);
                delete c;
            }
        }
    }
    CLSID bmpId; UINT n = 0, size = 0; GetImageEncodersSize(&n, &size);
    std::vector<BYTE> buf(size); auto* enc = (ImageCodecInfo*)buf.data(); GetImageEncoders(n, size, enc);
    for (UINT i = 0; i < n; ++i) if (wcscmp(enc[i].MimeType, L"image/png") == 0) bmpId = enc[i].Clsid;
    sheet.Save(bmp.c_str(), &bmpId);
}

}
