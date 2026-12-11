// Synchro's console-kit canvas (SkinKit.h): the kit's pieces after its stylesheets, at a bitmap's real size.
#include "SkinKit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace verity::tools::assets::synchro::kit {

namespace {

Colour Rgb(int r, int g, int b)
{
    return Colour{static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b)};
}

Colours Make(Variant variant)
{
    const Tokens& t = TokensOf(variant);
    Colours c{};
    if (variant == Variant::kOriginal) {
        // the kit's grounds lean red; on a 16-bit screen that reads maroon, so the fills are neutral
        c.bg = Rgb(8, 8, 8);
        c.surf = Rgb(16, 16, 16);
        c.card = c.bg;
        c.card2 = c.surf;
        c.line = Blend(t.accent, t.bg, 0.24);
        c.line2 = Blend(t.accent, t.bg, 0.5);
        c.acc = t.accent;
        c.accmid = c.line2;
        c.accdim = c.line;
        c.accink = Rgb(8, 8, 8);
        c.ink = t.ink;
        c.muted = Blend(t.ink, t.bg, 0.62);
        c.dim = Blend(t.ink, t.bg, 0.36);
        c.mint = t.mint;
        c.alert = t.alert;
        c.alertink = t.alertLift;
        c.alertfill = t.alert;
        c.blue = t.blue;
        c.bluelit = Rgb(124, 192, 255);
        c.hazA = Rgb(234, 166, 38);
        c.hazB = Rgb(71, 25, 13);
        c.wire = {Rgb(47, 58, 194), Rgb(31, 97, 146), Rgb(30, 142, 98)};
        c.wireAlpha = 0.36; // half the kit's: hard 1 px wires read louder than its antialiased ones
        c.cell = {Rgb(244, 102, 42), Rgb(186, 58, 30), Rgb(96, 28, 18)};
        c.original = true;
        return c;
    }
    const bool mono = variant == Variant::kMono;
    c.bg = t.bg;
    c.surf = t.surface;
    c.card = t.card;
    c.card2 = t.card2;
    c.line = t.line;
    c.line2 = t.line2;
    c.acc = t.gold;
    c.accmid = t.goldMid;
    c.accdim = t.goldDim;
    c.accink = t.card;
    c.ink = t.white;
    c.muted = t.muted;
    c.dim = t.greyMid;
    c.mint = t.grey;
    c.alert = t.red;
    c.alertink = mono ? t.bg : t.white;
    c.alertfill = t.redFill;
    c.blue = t.blue;
    c.bluelit = t.blueLit;
    c.hazA = t.goldMid;
    c.hazB = c.card;
    if (mono) {
        c.wire = {Rgb(106, 106, 106), Rgb(92, 92, 92), Rgb(80, 80, 80)};
        c.wireAlpha = 0.7;
        c.cell = {Rgb(240, 240, 240), Rgb(150, 150, 150), Rgb(78, 78, 78)};
    } else {
        c.wire = {t.blue, Rgb(75, 88, 168), Rgb(63, 74, 143)};
        c.wireAlpha = 0.55;
        c.cell = {t.gold, t.red, t.redFill};
    }
    return c;
}

// A channel as a 5-bit screen holds it.
std::uint8_t Step(std::uint8_t v)
{
    const int level = static_cast<int>(std::lround(v / 255.0 * 31.0));
    return static_cast<std::uint8_t>((level << 3) | (level >> 2));
}

const GlyphFaceData* GlyphOf(const GlyphFace& face, char c)
{
    for (std::size_t i = 0; i < face.count; ++i) {
        if (face.glyphs[i].c == c) {
            return &face.glyphs[i];
        }
    }
    return nullptr;
}

std::string AsSet(const std::string& text, const GlyphFace& face)
{
    std::string out = text;
    if (face.capsOnly) {
        for (char& ch : out) {
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        }
    }
    return out;
}

bool SameColour(Colour a, Colour b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

} // namespace

const Colours& ColoursOf(Variant variant)
{
    static const Colours original = Make(Variant::kOriginal);
    static const Colours modern = Make(Variant::kModern);
    static const Colours mono = Make(Variant::kMono);
    return variant == Variant::kOriginal ? original : variant == Variant::kModern ? modern : mono;
}

Colour Blend(Colour fg, Colour bg, double alpha)
{
    const auto mix = [alpha](std::uint8_t f, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::lround(f * alpha + b * (1.0 - alpha)));
    };
    return Colour{mix(fg.r, bg.r), mix(fg.g, bg.g), mix(fg.b, bg.b)};
}

Canvas::Canvas(const Picture& original, Variant v, Colour fill)
    : c(ColoursOf(v)), variant(v), original_(original), width_(original.width), height_(original.height),
      pixels_(original.pixels.size(), fill), opaque_(original.pixels.size(), 1)
{
}

void Canvas::Put(int x, int y, Colour colour)
{
    if (x < 0 || y < 0 || x >= width_ || y >= height_) {
        return;
    }
    const auto at = static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x);
    pixels_[at] = colour;
    opaque_[at] = 1;
}

Colour Canvas::Get(int x, int y) const
{
    x = std::clamp(x, 0, std::max(0, width_ - 1));
    y = std::clamp(y, 0, std::max(0, height_ - 1));
    if (pixels_.empty()) {
        return c.bg;
    }
    return pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
}

void Canvas::Fill(int x0, int y0, int x1, int y1, Colour colour)
{
    for (int y = std::max(0, y0); y <= std::min(y1, height_ - 1); ++y) {
        for (int x = std::max(0, x0); x <= std::min(x1, width_ - 1); ++x) {
            Put(x, y, colour);
        }
    }
}

void Canvas::Frame(int x0, int y0, int x1, int y1, Colour colour, int width)
{
    for (int i = 0; i < width; ++i) {
        HLine(x0 + i, x1 - i, y0 + i, colour);
        HLine(x0 + i, x1 - i, y1 - i, colour);
        VLine(x0 + i, y0 + i, y1 - i, colour);
        VLine(x1 - i, y0 + i, y1 - i, colour);
    }
}

void Canvas::HLine(int x0, int x1, int y, Colour colour)
{
    Fill(std::min(x0, x1), y, std::max(x0, x1), y, colour);
}

void Canvas::VLine(int x, int y0, int y1, Colour colour)
{
    Fill(x, std::min(y0, y1), x, std::max(y0, y1), colour);
}

void Canvas::Line(int x0, int y0, int x1, int y1, Colour colour)
{
    const int dx = std::abs(x1 - x0);
    const int dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1;
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        Put(x0, y0, colour);
        if (x0 == x1 && y0 == y1) {
            return;
        }
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void Canvas::Clear(int x0, int y0, int x1, int y1)
{
    for (int y = std::max(0, y0); y <= std::min(y1, height_ - 1); ++y) {
        for (int x = std::max(0, x0); x <= std::min(x1, width_ - 1); ++x) {
            opaque_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)] = 0;
        }
    }
}

int Canvas::TextWidth(const std::string& text, TypeRole role, Variant variant)
{
    const GlyphFace& face = Face(role, variant);
    const std::string set = AsSet(text, face);
    long width64 = 0;
    for (std::size_t i = 0; i < set.size(); ++i) {
        const GlyphFaceData* g = GlyphOf(face, set[i]);
        width64 += (g != nullptr ? g->advance64 : 0) + (i + 1 < set.size() ? face.tracking * 64 : 0);
    }
    return static_cast<int>((width64 + 32) / 64);
}

int Canvas::Cap(TypeRole role) const
{
    return Face(role, variant).cap;
}

int Canvas::Text(int x, int y, const std::string& text, TypeRole role, Colour colour, Align align)
{
    const GlyphFace& face = Face(role, variant);
    const std::string set = AsSet(text, face);
    const int width = TextWidth(text, role);
    if (align == Align::kCentre) {
        x -= width / 2;
    } else if (align == Align::kRight) {
        x -= width;
    }
    long pen64 = static_cast<long>(x) * 64;
    for (const char ch : set) {
        const GlyphFaceData* g = GlyphOf(face, ch);
        if (g == nullptr) {
            continue;
        }
        const int gx = static_cast<int>((pen64 + 32) / 64) + g->left;
        const int rows = g->width > 0 ? static_cast<int>(std::char_traits<char>::length(g->rows)) / g->width : 0;
        for (int r = 0; r < rows; ++r) {
            for (int k = 0; k < g->width; ++k) {
                const int level = GlyphLevel(g->rows[r * g->width + k]);
                if (level > 0) {
                    const int px = gx + k;
                    const int py = y + g->top + r;
                    Put(px, py, Blend(colour, Get(px, py), level / 15.0));
                }
            }
        }
        pen64 += g->advance64 + face.tracking * 64;
    }
    return width;
}

void Canvas::TextMid(int x0, int y0, int x1, int y1, const std::string& text, TypeRole role, Colour colour)
{
    const int cap = Cap(role);
    Text((x0 + x1 + 1) / 2, y0 + (y1 - y0 + 1 - cap) / 2, text, role, colour, Align::kCentre);
}

void Canvas::TextSolid(int x, int y, const std::string& text, TypeRole role, Colour colour, bool outline, Align align)
{
    const GlyphFace& face = Face(role, variant);
    const std::string set = AsSet(text, face);
    const int width = TextWidth(text, role);
    if (align == Align::kCentre) {
        x -= width / 2;
    } else if (align == Align::kRight) {
        x -= width;
    }
    // Every pixel the glyph covers at all is the text's own shape: full coverage in the ink, partial coverage the ink
    // blended onto the ground the sprite sits on (the panel's fill), so thin strokes (the bowl of an R or an O, which
    // the faces draw at half coverage) keep their shape instead of dropping out of a 1-bit cut.
    struct Inked {
        int x, y, level;
    };
    std::vector<Inked> inked;
    long pen64 = static_cast<long>(x) * 64;
    for (const char ch : set) {
        const GlyphFaceData* g = GlyphOf(face, ch);
        if (g == nullptr) {
            continue;
        }
        const int gx = static_cast<int>((pen64 + 32) / 64) + g->left;
        const int rows = g->width > 0 ? static_cast<int>(std::char_traits<char>::length(g->rows)) / g->width : 0;
        for (int r = 0; r < rows; ++r) {
            for (int k = 0; k < g->width; ++k) {
                const int level = GlyphLevel(g->rows[r * g->width + k]);
                if (level >= 3) {
                    inked.push_back({gx + k, y + g->top + r, level});
                }
            }
        }
        pen64 += g->advance64 + face.tracking * 64;
    }
    const Colour ground = outline || O() ? c.bg : c.card;
    if (outline) {
        for (const Inked& p : inked) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    Put(p.x + dx, p.y + dy, c.bg);
                }
            }
        }
    }
    for (const Inked& p : inked) {
        Put(p.x, p.y, p.level >= 12 ? colour : Blend(colour, ground, p.level / 15.0));
    }
}

void Canvas::Glow(int x0, int y0, int x1, int y1, Colour colour, Colour base, bool inward)
{
    const double steps[] = {0.25, 0.12};
    for (int i = 1; i <= 2; ++i) {
        const Colour ring = Blend(colour, base, steps[i - 1]);
        if (inward) {
            Frame(x0 + i, y0 + i, x1 - i, y1 - i, ring);
        } else {
            // the corners cut, so the ring reads round and not as a second frame
            HLine(x0 - 1, x1 + 1, y0 - i, ring);
            HLine(x0 - 1, x1 + 1, y1 + i, ring);
            VLine(x0 - i, y0 - 1, y1 + 1, ring);
            VLine(x1 + i, y0 - 1, y1 + 1, ring);
        }
    }
}

void Canvas::Hazard(int x0, int y0, int x1, int y1, bool red)
{
    if (O()) {
        const Colour a = red ? c.alert : c.hazA;
        const Colour b = red ? c.bg : c.hazB;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                Put(x, y, ((x + (y1 - y) / 2) % 12) < 6 ? a : b);
            }
        }
        if (!red) {
            HLine(x0, x1, y0, c.acc);
            HLine(x0, x1, y1, c.acc);
        }
        return;
    }
    const Colour hatch = red ? c.alert : c.hazA;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if ((x + (y1 - y)) % 6 == 0) {
                Put(x, y, Blend(hatch, Get(x, y), 0.85));
            }
        }
    }
    HLine(x0, x1, y1 + 1, c.line2);
}

void Canvas::Marker(int x, int y, TypeRole role)
{
    const int cap = Cap(role);
    if (O()) {
        for (int i = 0; i < 3; ++i) {
            VLine(x + i, y + 1 + i, y + cap - 2 - i, c.acc);
        }
    } else {
        Fill(x, y + cap / 2 - 1, x + 2, y + cap / 2 + 1, c.acc);
    }
}

void Canvas::Head(int x0, int y0, int x1, int h, const std::string& title, const std::string& meta, bool dot)
{
    const int cap = Cap(TypeRole::kLabel);
    const int ty = y0 + (h - cap) / 2;
    const int my = y0 + (h - Cap(TypeRole::kMicro)) / 2;
    if (O()) {
        Fill(x0, y0, x1, y0 + h - 1, c.surf);
        HLine(x0, x1, y0 + h - 1, c.line2);
        Marker(x0 + 6, ty, TypeRole::kLabel);
        Text(x0 + 12, ty, title, TypeRole::kLabel, c.acc);
        if (!meta.empty()) {
            Text(x1 - 6, my, meta, TypeRole::kMicro, c.muted, Align::kRight);
        }
        return;
    }
    if (dot) {
        Marker(x0 + 8, ty, TypeRole::kLabel);
    }
    Text(x0 + (dot ? 14 : 8), ty, title, TypeRole::kLabel, c.ink);
    if (!meta.empty()) {
        Text(x1 - 8, my, meta, TypeRole::kMicro, c.dim, Align::kRight);
    }
    HLine(x0, x1, y0 + h - 1, c.line);
}

void Canvas::Well(int x0, int y0, int x1, int y1, bool underline)
{
    if (O()) {
        Fill(x0, y0, x1, y1, c.bg);
        Frame(x0, y0, x1, y1, c.line2);
    } else if (underline) {
        HLine(x0, x1, y1, c.line2);
    } else {
        Fill(x0, y0, x1, y1, c.bg);
    }
}

void Canvas::Button(int x0, int y0, int x1, int y1, const std::string& label, State state, Kind kind, TypeRole role)
{
    const Colour base = Get(x0, y0);
    if (O()) {
        if (kind == Kind::kDanger) {
            const bool hot = state == State::kHover || state == State::kPressed;
            Fill(x0, y0, x1, y1, hot ? c.alert : c.bg);
            Frame(x0, y0, x1, y1, c.alert);
            TextMid(x0, y0, x1, y1, label, role, hot ? c.alertink : c.alert);
        } else if (state == State::kPressed) {
            Fill(x0 + 2, y0 + 2, x1 - 2, y1 - 2, Rgb(189, 107, 24));
            TextMid(x0, y0, x1, y1, label, role, c.accink);
        } else if (state == State::kHover || kind == Kind::kPrimary) {
            Fill(x0 + 2, y0 + 2, x1 - 2, y1 - 2, c.acc);
            Glow(x0 + 2, y0 + 2, x1 - 2, y1 - 2, c.acc, base, false);
            TextMid(x0, y0, x1, y1, label, role, c.accink);
        } else if (state == State::kDisabled) {
            const Colour off = Blend(c.acc, c.bg, 0.36);
            Fill(x0 + 2, y0 + 2, x1 - 2, y1 - 2, c.bg);
            Frame(x0 + 2, y0 + 2, x1 - 2, y1 - 2, off);
            TextMid(x0, y0, x1, y1, label, role, off);
        } else {
            Fill(x0 + 2, y0 + 2, x1 - 2, y1 - 2, c.bg);
            Frame(x0 + 2, y0 + 2, x1 - 2, y1 - 2, c.acc);
            TextMid(x0, y0, x1, y1, label, role, c.acc);
        }
        return;
    }
    if (kind == Kind::kDanger) {
        if (state == State::kHover || state == State::kPressed) {
            Fill(x0, y0, x1, y1, c.alert);
            TextMid(x0, y0, x1, y1, label, role, c.alertink);
        } else {
            Fill(x0, y0, x1, y1, Mono() ? Rgb(66, 66, 66) : Blend(c.alert, c.card, 0.20));
            TextMid(x0, y0, x1, y1, label, role, c.alert);
        }
    } else if (state == State::kPressed) {
        Fill(x0, y0, x1, y1, c.accmid);
        TextMid(x0, y0, x1, y1, label, role, c.accink);
    } else if (state == State::kHover || kind == Kind::kPrimary) {
        Fill(x0, y0, x1, y1, c.acc);
        TextMid(x0, y0, x1, y1, label, role, c.accink);
    } else if (state == State::kDisabled) {
        Fill(x0, y0, x1, y1, c.card2);
        TextMid(x0, y0, x1, y1, label, role, c.dim);
    } else if (kind == Kind::kOutline) {
        Frame(x0, y0, x1, y1, c.line2);
        TextMid(x0, y0, x1, y1, label, role, c.ink);
    } else {
        Fill(x0, y0, x1, y1, c.card2);
        TextMid(x0, y0, x1, y1, label, role, c.ink);
    }
}

void Canvas::Scrollbar(int x0, int y0, int x1, int y1, int t0, int t1)
{
    const int xm = (x0 + x1) / 2;
    const auto chevrons = [&](Colour colour) {
        for (int i = 0; i < 4; ++i) {
            Put(xm - i, y0 + 6 + i, colour);
            Put(xm + 1 + i, y0 + 6 + i, colour);
            Put(xm - i, y1 - 15 + 9 - i, colour);
            Put(xm + 1 + i, y1 - 15 + 9 - i, colour);
        }
    };
    if (O()) {
        Fill(x0, y0, x1, y1, c.bg);
        Frame(x0, y0, x1, y1, c.line2);
        HLine(x0, x1, y0 + 15, c.line2);
        HLine(x0, x1, y1 - 15, c.line2);
        chevrons(c.ink);
        VLine(xm, y0 + 16, y1 - 16, c.line);
        VLine(xm + 1, y0 + 16, y1 - 16, c.line);
        if (t1 >= t0) {
            Fill(x0 + 3, t0, x1 - 3, t1, c.ink);
            Frame(x0 + 3, t0, x1 - 3, t1, c.acc);
        }
        return;
    }
    chevrons(c.muted);
    VLine(xm, y0 + 16, y1 - 16, c.line);
    if (t1 >= t0) {
        Fill(xm - 2, t0, xm + 3, t1, Get(x0, y0 + 20));
        Fill(xm - 1, t0 + 1, xm + 2, t1 - 1, c.acc);
    }
}

void Canvas::Cells(int x0, int y0, int n, int lit, Colour tone, int cw, int gap, int h)
{
    const Colour base = Get(x0, y0);
    for (int i = 0; i < n; ++i) {
        const int xa = x0 + i * (cw + gap);
        if (O()) {
            Fill(xa, y0, xa + cw - 1, y0 + h - 1, i < lit ? tone : Blend(tone, base, 0.12));
        } else if (i < lit) {
            Fill(xa, y0, xa + cw - 1, y0 + h - 1, Blend(tone, base, 0.45));
            Frame(xa, y0, xa + cw - 1, y0 + h - 1, tone);
        } else {
            Frame(xa, y0, xa + cw - 1, y0 + h - 1, SameColour(base, c.card2) ? c.line2 : c.card2);
        }
    }
}

void Canvas::Progress(int x0, int y0, int x1, double frac, Colour tone)
{
    if (O()) {
        Fill(x0, y0, x1, y0 + 6, c.bg);
        Frame(x0, y0, x1, y0 + 6, c.line2);
        const int xe = x0 + 1 + static_cast<int>((x1 - x0 - 2) * frac);
        if (frac > 0.0) {
            Fill(x0 + 1, y0 + 1, xe, y0 + 5, tone);
        }
        return;
    }
    for (int x = x0; x <= x1; x += 5) {
        Put(x, y0 + 3, Mono() ? Rgb(70, 70, 70) : c.accdim);
    }
    if (frac > 0.0) {
        Fill(x0, y0 + 2, x0 + static_cast<int>((x1 - x0) * frac), y0 + 3, tone);
    }
}

void Canvas::HexField(int x0, int y0, int x1, int y1, bool lit, int lx, int ly)
{
    const Colour base = Get(x0 + 1, y0 + 1);
    // clipped to the field's rectangle
    const auto put = [&](int x, int y, Colour colour) {
        if (x >= x0 && x <= x1 && y >= y0 && y <= y1) {
            Put(x, y, colour);
        }
    };
    const auto line = [&](int ax, int ay, int bx, int by, Colour colour) {
        const int dx = std::abs(bx - ax);
        const int dy = -std::abs(by - ay);
        const int sx = ax < bx ? 1 : -1;
        const int sy = ay < by ? 1 : -1;
        int err = dx + dy;
        while (true) {
            put(ax, ay, colour);
            if (ax == bx && ay == by) {
                return;
            }
            const int e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                ax += sx;
            }
            if (e2 <= dx) {
                err += dx;
                ay += sy;
            }
        }
    };
    Fill(x0, y0, x1, y1, base);
    struct Cell {
        int ox;
        int oy;
    };
    std::vector<Cell> cells;
    const int cols = (x1 - x0) / 11 + 3;
    const int rows = (y1 - y0) / 16 + 3;
    for (int cx = -1; cx < cols; ++cx) {
        for (int cy = -1; cy < rows; ++cy) {
            const int ox = x0 + cx * 11;
            const int oy = y0 + cy * 16 + ((cx % 2) != 0 ? 8 : 0);
            const int band = std::clamp(3 * (oy + 8 - y0) / std::max(1, y1 - y0), 0, 2);
            const int edge = std::min({ox + 8 - x0, x1 - ox - 8, oy + 8 - y0, y1 - oy - 8});
            const double a = c.wireAlpha * (edge < 12 ? 0.35 : edge < 28 ? 0.7 : 1.0);
            const Colour wire = Blend(c.wire[static_cast<std::size_t>(band)], base, a);
            const int px[] = {ox + 4, ox + 11, ox + 15, ox + 11, ox + 4, ox};
            const int py[] = {oy, oy, oy + 8, oy + 16, oy + 16, oy + 8};
            for (int k = 0; k < 6; ++k) {
                line(px[k], py[k], px[(k + 1) % 6], py[(k + 1) % 6], wire);
            }
            cells.push_back({ox, oy});
        }
    }
    if (!lit) {
        return;
    }
    std::stable_sort(cells.begin(), cells.end(), [&](const Cell& a, const Cell& b) {
        const int da = (a.ox + 8 - lx) * (a.ox + 8 - lx) + (a.oy + 8 - ly) * (a.oy + 8 - ly);
        const int db = (b.ox + 8 - lx) * (b.ox + 8 - lx) + (b.oy + 8 - ly) * (b.oy + 8 - ly);
        return da < db;
    });
    for (std::size_t i = 0; i < std::min<std::size_t>(19, cells.size()); ++i) {
        const Cell& cell = cells[i];
        const Colour tone = i < 3 ? c.cell[0] : i < 9 ? c.cell[1] : Blend(c.cell[2], base, 0.6);
        // the inner hexagon, flat top and bottom, filled row by row
        for (int y = cell.oy + 2; y <= cell.oy + 14; ++y) {
            const int d = std::abs(y - (cell.oy + 8));
            const int inset = (d + 1) / 2;
            for (int x = cell.ox + 2 + inset; x <= cell.ox + 13 - inset; ++x) {
                put(x, y, tone);
            }
        }
    }
}

void Canvas::Icon(int x0, int y0, int x1, int y1, const std::string& name, Colour colour)
{
    const std::vector<std::string>& rows = IconRows(name);
    if (rows.empty()) {
        return;
    }
    const int w = static_cast<int>(rows.front().size());
    const int h = static_cast<int>(rows.size());
    const int ox = x0 + (x1 - x0 + 1 - w) / 2;
    const int oy = y0 + (y1 - y0 + 1 - h) / 2;
    for (int r = 0; r < h; ++r) {
        for (int k = 0; k < w; ++k) {
            const char p = rows[static_cast<std::size_t>(r)][static_cast<std::size_t>(k)];
            if (p == '#' || p == '+') {
                Put(ox + k, oy + r, colour);
            }
        }
    }
}

void Canvas::Grid(int x0, int y0, int columns, int rows, int pitchX, int pitchY)
{
    const int x1 = x0 + columns * pitchX;
    const int y1 = y0 + rows * pitchY;
    if (O()) {
        Fill(x0, y0, x1, y1, c.bg);
        Frame(x0, y0, x1, y1, c.line2);
        for (int i = 1; i < columns; ++i) {
            VLine(x0 + i * pitchX, y0 + 1, y1 - 1, c.line);
        }
        for (int j = 1; j < rows; ++j) {
            HLine(x0 + 1, x1 - 1, y0 + j * pitchY, c.line);
        }
        return;
    }
    const Colour between = Get(x0, y0);
    Fill(x0, y0, x1, y1, c.bg);
    for (int i = 1; i < columns; ++i) {
        VLine(x0 + i * pitchX, y0, y1, between);
    }
    for (int j = 1; j < rows; ++j) {
        HLine(x0, x1, y0 + j * pitchY, between);
    }
}

void Canvas::Paste(const Picture& from, int x0, int y0, int x1, int y1)
{
    if (from.width != width_ || from.height != height_) {
        return;
    }
    for (int y = std::max(0, y0); y <= std::min(y1, height_ - 1); ++y) {
        for (int x = std::max(0, x0); x <= std::min(x1, width_ - 1); ++x) {
            const std::size_t at = from.At(x, y);
            pixels_[at] = from.pixels[at];
            opaque_[at] = from.opaque[at];
        }
    }
}

namespace {

// `colour` moved by `steps` 15-bit steps, never to the transparent black.
Colour Shade(Colour colour, int steps)
{
    const auto move = [steps](std::uint8_t v) {
        return static_cast<std::uint8_t>(std::clamp(static_cast<int>(v) + 8 * steps, 8, 248));
    };
    return steps == 0 ? colour : Colour{move(colour.r), move(colour.g), move(colour.b)};
}

} // namespace

// The post layer's grain (Modern, Mono): on open card only (a card pixel whose eight neighbours are card too, so
// never on text, rules or the wells the game draws into), from a fixed pattern: 1 pixel in 8 one 15-bit step up,
// 1 in 16 one step down.
int Canvas::Grain(int x, int y) const
{
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const Colour n = Get(x + dx, y + dy);
            if (x + dx < 0 || y + dy < 0 || x + dx >= W() || y + dy >= H() || n.r != c.card.r || n.g != c.card.g ||
                n.b != c.card.b) {
                return 0;
            }
        }
    }
    const auto ux = static_cast<std::uint32_t>(x);
    const auto uy = static_cast<std::uint32_t>(y);
    const std::uint32_t h = ((ux * 73856093U) ^ (uy * 19349663U)) % 16U;
    if (h == 1U || h == 9U) {
        return 1;
    }
    return h == 4U ? -1 : 0;
}

// The post layer's vignette (Modern, Mono), on the 640 x 480 screens only: the outer 80 px one 15-bit step darker,
// the outer 40 solid and the next 40 dithered.
int Canvas::Vignette(int x, int y) const
{
    if (W() != 640 || H() != 480) {
        return 0;
    }
    const int edge = std::min(std::min(x, y), std::min(W() - 1 - x, H() - 1 - y));
    if (edge < 40) {
        return -1;
    }
    return edge < 80 && (x + y) % 2 == 0 ? -1 : 0;
}

Picture Canvas::Finish(bool ownShape) const
{
    Picture out = original_;
    const Picture shape = ownShape ? original_ : WithoutThinHoles(original_);
    // The original's black outline lines (one or two pixels, drawn on both sides) are its art, not a window: where
    // the painter drew over one, the line is drawn too, also where it runs out to the bitmap's edge (which
    // WithoutThinHoles leaves). Kept transparent they show as black seams through the new art.
    const auto line = [&](int x, int y) {
        const auto on = [&](int px, int py) { return shape.Drawn(px, py); };
        return (on(x - 1, y) && (on(x + 1, y) || on(x + 2, y))) || (on(x - 2, y) && on(x + 1, y)) ||
               (on(x, y - 1) && (on(x, y + 1) || on(x, y + 2))) || (on(x, y - 2) && on(x, y + 1));
    };
    for (std::size_t at = 0; at < out.pixels.size(); ++at) {
        const int px = static_cast<int>(at % static_cast<std::size_t>(out.width));
        const int py = static_cast<int>(at / static_cast<std::size_t>(out.width));
        const bool drawn =
            opaque_[at] != 0 && (ownShape || shape.opaque[at] != 0 || (!shape.Drawn(px, py) && line(px, py)));
        if (!drawn) {
            out.opaque[at] = 0;
            out.pixels[at] = Colour{};
            continue;
        }
        const Colour colour = pixels_[at];
        Colour q{Step(colour.r), Step(colour.g), Step(colour.b)};
        if (!O()) {
            q = Shade(q, Grain(px, py) + Vignette(px, py));
        }
        if (q.r == 0 && q.g == 0 && q.b == 0) {
            q = Rgb(8, 8, 8); // pure black is the game's transparent key
        }
        out.opaque[at] = 1;
        out.pixels[at] = q;
    }
    return out;
}

} // namespace verity::tools::assets::synchro::kit
