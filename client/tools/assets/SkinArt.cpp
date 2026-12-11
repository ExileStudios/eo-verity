#include "SkinArt.h"

#include "SkinKit.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <deque>

namespace verity::tools::assets::synchro {

namespace {

// The palette: every colour a variant draws comes from its palette, or is mixed from it. Each follows the console
// kit theme of its name, token for token, at the values a 16-bit (5-5-5) bitmap holds: Original a near-black ground,
// panels and wells each framed once in 1 px amber at half strength, the accent for headings, live values and lit
// keys, a warm white for names, mint for nominal, red alarms, hazard bands; Modern frameless charcoal blocks on the
// plate, white hairlines at 10 to 15 %, gold for the primary key and key values, sentence case for names and rows;
// Mono Modern's shapes with every token in greys, lit in white.
struct Palette {
    Colour ground;     // the page, wells, list bodies
    Colour plate;      // a panel's or dialog's body
    Colour strip;      // header strips
    Colour key;        // a normal key's fill
    Colour well;       // a well's fill
    Colour line;       // the ordinary 1 px frame (Modern: the hairline edge)
    Colour lineSoft;   // dividers, grid lines, an unlit track
    Colour lineHi;     // a dialog's frame, the active frame
    Colour shade;      // a dark outline round ink over the map
    Colour text;       // captions and headings
    Colour textHot;    // names, values, the ink
    Colour textDim;    // muted text, cell indexes
    Colour amber;      // the accent: lit keys, thumbs, values
    Colour amberDeep;  // a pressed key's fill
    Colour amberLit;   // a lit key's edge
    Colour amberInk;   // text on an accent fill
    Colour amberMid;   // Modern's gold-mid: captions, hatch lines
    Colour orange;     // the hazard band's light stripe (Modern: the hatch line)
    Colour stripeDark; // the hazard band's dark stripe (Modern: the card under the hatch)
    Colour alarm;
    Colour alarmLift; // text on a red fill
    Colour mint;
    Colour blue;
    Colour groove;     // a scroll track's centre line
    Colour glow1;      // the first ring of the accent's glow (Original) or bloom
    Colour glow2;      // the second ring
    Colour fieldTop;   // the hex field's lines, top band
    Colour fieldMid;   // middle band
    Colour fieldLow;   // bottom band
    Colour hitHot;     // the lit cluster: centre cells
    Colour hitRing;    // its ring
    Colour hitOuter;   // its outer, partial ring
    bool framed;       // panels and wells framed (Original); else frameless blocks
    bool sentenceCase; // names, rows and field labels in sentence case (Modern, Mono)
    bool grey;         // our own pixels drawn in greys at the end (Mono)
};

constexpr Colour Hex(std::uint32_t rgb)
{
    return Colour{static_cast<std::uint8_t>(rgb >> 16), static_cast<std::uint8_t>((rgb >> 8) & 0xff),
                  static_cast<std::uint8_t>(rgb & 0xff)};
}

// A token as a 16-bit screen shows it: each channel to its nearest 5-bit step. A near-black token (the kit's
// grounds, which lean a shade warm or cool) becomes the first neutral step, so it neither tints nor turns into the
// game's transparent black.
Colour Screen(Colour c)
{
    if (std::max({c.r, c.g, c.b}) < 12) {
        return Hex(0x080808);
    }
    const auto step = [](std::uint8_t v) {
        const int level = (v * 31 + 127) / 255;
        return static_cast<std::uint8_t>((level << 3) | (level >> 2));
    };
    return Colour{step(c.r), step(c.g), step(c.b)};
}

// `over` blended `percent` % onto `under`, as a screen shows it.
Colour Blend(Colour under, Colour over, int percent)
{
    const auto mix = [&](std::uint8_t u, std::uint8_t o) {
        return static_cast<std::uint8_t>((u * (100 - percent) + o * percent + 50) / 100);
    };
    return Screen(Colour{mix(under.r, over.r), mix(under.g, over.g), mix(under.b, over.b)});
}

// A variant's palette from its kit tokens (SkinTokens.cpp); the few colours the kit has no token for (the pressed
// key, the hazard stripes, the hex field's lines, the lit cluster) are the spec's.
Palette PaletteOf(Variant variant)
{
    const Tokens& t = TokensOf(variant);
    Palette p{};
    if (variant == Variant::kOriginal) {
        p.ground = Screen(t.bg);
        p.plate = Screen(t.surface);
        p.strip = Screen(t.surface2);
        p.key = Screen(t.surface2);
        p.well = Screen(t.bg);
        p.line = Screen(t.border);
        p.lineSoft = Screen(t.borderSoft);
        p.lineHi = Screen(t.accent);
        p.shade = Screen(t.bg);
        p.text = Screen(t.accent);
        p.textHot = Screen(t.ink);
        p.textDim = Screen(t.muted);
        p.amber = Screen(t.accent);
        p.amberDeep = Hex(0xbd6b18);
        p.amberLit = Screen(t.accent);
        p.amberInk = Screen(t.accentInk);
        p.amberMid = Screen(t.border);
        p.orange = Hex(0xe7a529);
        p.stripeDark = Hex(0x4a1810);
        p.alarm = Screen(t.alert);
        p.alarmLift = Screen(t.alertLift);
        p.mint = Screen(t.mint);
        p.blue = Screen(t.blue);
        p.groove = Screen(t.borderSoft);
        p.glow1 = Blend(t.bg, t.accent, 25);
        p.glow2 = Blend(t.bg, t.accent, 12);
        p.fieldTop = Hex(0x101842);
        p.fieldMid = Hex(0x102139);
        p.fieldLow = Hex(0x102918);
        p.hitHot = Hex(0xff9429);
        p.hitRing = Hex(0xe75a18);
        p.hitOuter = Hex(0x7b2110);
        p.framed = true;
        return p;
    }
    // Modern, and Mono: the same tokens in greys
    const bool mono = variant == Variant::kMono;
    p.ground = Screen(t.plate);
    p.plate = Screen(t.card);
    p.strip = Screen(t.card);
    p.key = Screen(t.card2);
    p.well = Screen(t.plate);
    p.line = Screen(t.line);
    p.lineSoft = Screen(t.line);
    p.lineHi = Screen(t.line2);
    p.shade = Screen(t.plate);
    p.text = mono ? Screen(t.gold) : Screen(t.white);
    p.textHot = Screen(t.white);
    p.textDim = Screen(t.muted);
    p.amber = Screen(t.gold);
    p.amberDeep = Screen(t.goldMid);
    p.amberLit = p.amber;
    p.amberInk = Screen(t.card);
    p.amberMid = Screen(t.goldMid);
    p.orange = p.amberMid;
    p.stripeDark = p.plate;
    p.alarm = Screen(t.red);
    p.alarmLift = mono ? Screen(t.redFill) : Hex(0x422118);
    p.mint = Screen(t.grey);
    p.blue = Screen(t.blueLit);
    p.groove = Screen(t.line);
    p.glow1 = Blend(t.card, t.gold, 20);
    p.glow2 = Blend(t.card, t.gold, 8);
    p.fieldTop = mono ? Hex(0x393939) : Hex(0x313963);
    p.fieldMid = Screen(t.line2);
    p.fieldLow = Screen(t.line2);
    p.hitHot = Screen(t.gold);
    p.hitRing = mono ? Screen(t.grey) : Screen(t.red);
    p.hitOuter = mono ? Hex(0x424242) : Hex(0x7b2110);
    p.framed = false;
    p.sentenceCase = true;
    p.grey = mono;
    return p;
}

// The palette of the bitmap being drawn (Draw sets it).
thread_local Palette pal = PaletteOf(Variant::kOriginal);
// The variant of the bitmap being drawn, for its type.
thread_local Variant drawing = Variant::kOriginal;

std::uint8_t Byte(double value)
{
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0, 255.0)));
}

Colour Mix(Colour from, Colour to, double amount)
{
    return {Byte(from.r + (to.r - from.r) * amount), Byte(from.g + (to.g - from.g) * amount),
            Byte(from.b + (to.b - from.b) * amount)};
}

Colour Times(Colour c, double factor)
{
    return {Byte(c.r * factor), Byte(c.g * factor), Byte(c.b * factor)};
}

double Luma(Colour c)
{
    return 0.299 * c.r + 0.587 * c.g + 0.114 * c.b;
}

Colour PlateAt(int /*x*/, int /*y*/)
{
    return pal.plate; // flat: depth comes from the ground's steps, not texture
}

Colour WellAt(int /*x*/, int /*y*/)
{
    return pal.well; // flat: the hex field lives only in the title's field panel
}

// What each pixel shows, so text can clear its rectangle back to what lies under it.
enum Material : std::uint8_t { kPlateMaterial, kWellMaterial, kSpriteMaterial, kLineMaterial, kOpMaterial };

struct Canvas {
    Picture picture;
    std::vector<std::uint8_t> material;
    std::vector<Colour> under; // what an operation drew, before any text

    explicit Canvas(const Picture& original) : picture(original)
    {
        material.assign(picture.pixels.size(), kPlateMaterial);
        under.assign(picture.pixels.size(), pal.plate);
    }
    int width() const { return picture.width; }
    int height() const { return picture.height; }
    bool Drawn(int x, int y) const { return picture.Drawn(x, y); }
    void Put(int x, int y, Colour c, Material m)
    {
        if (!Drawn(x, y)) {
            return;
        }
        const std::size_t at = picture.At(x, y);
        picture.pixels[at] = c;
        material[at] = m;
        if (m == kOpMaterial) {
            under[at] = c;
        }
    }
    void Paint(int x, int y, Colour c) // text and icons: over whatever is there, keeping its material
    {
        if (Drawn(x, y)) {
            picture.pixels[picture.At(x, y)] = c;
        }
    }
    void Ink(int x, int y, Colour c) // text that is the bitmap's own shape: drawn where it falls
    {
        if (x >= 0 && y >= 0 && x < width() && y < height()) {
            const std::size_t at = picture.At(x, y);
            picture.opaque[at] = 1;
            picture.pixels[at] = c;
            material[at] = kSpriteMaterial;
        }
    }
};

// ----- The layout base: panels, wells and lines where the original's are; small sprites flat.

std::vector<double> Lumas(const Picture& p)
{
    std::vector<double> out(p.pixels.size());
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = Luma(p.pixels[i]);
    }
    return out;
}

// The mean of `values` over the drawn pixels within `radius` of each pixel (integral images).
std::vector<double> Blur(const Picture& p, const std::vector<double>& values, int radius)
{
    const int w = p.width;
    const int h = p.height;
    const auto stride = static_cast<std::size_t>(w) + 1;
    std::vector<double> sum(stride * (static_cast<std::size_t>(h) + 1), 0.0);
    std::vector<double> count(sum.size(), 0.0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t at = p.At(x, y);
            const double drawn = p.opaque[at] != 0 ? 1.0 : 0.0;
            const std::size_t cell = (static_cast<std::size_t>(y) + 1) * stride + static_cast<std::size_t>(x) + 1;
            sum[cell] = values[at] * drawn + sum[cell - 1] + sum[cell - stride] - sum[cell - stride - 1];
            count[cell] = drawn + count[cell - 1] + count[cell - stride] - count[cell - stride - 1];
        }
    }
    std::vector<double> out(values.size(), 0.0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto x0 = static_cast<std::size_t>(std::max(0, x - radius));
            const auto y0 = static_cast<std::size_t>(std::max(0, y - radius));
            const auto x1 = static_cast<std::size_t>(std::min(w, x + radius + 1));
            const auto y1 = static_cast<std::size_t>(std::min(h, y + radius + 1));
            const auto box = [&](const std::vector<double>& t) {
                return t[y1 * stride + x1] - t[y0 * stride + x1] - t[y1 * stride + x0] + t[y0 * stride + x0];
            };
            const double n = box(count);
            out[p.At(x, y)] = n > 0 ? box(sum) / n : 0.0;
        }
    }
    return out;
}

struct Component {
    std::vector<std::size_t> pixels;
    int left = 1 << 30;
    int top = 1 << 30;
    int right = -1;
    int bottom = -1;
};

std::vector<Component> Components(const Picture& p, std::vector<int>& label)
{
    label.assign(p.pixels.size(), -1);
    std::vector<Component> out;
    std::deque<std::pair<int, int>> queue;
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            if (!p.Drawn(x, y) || label[p.At(x, y)] >= 0) {
                continue;
            }
            Component c;
            const int id = static_cast<int>(out.size());
            label[p.At(x, y)] = id;
            queue.emplace_back(x, y);
            while (!queue.empty()) {
                const auto [cx, cy] = queue.front();
                queue.pop_front();
                c.pixels.push_back(p.At(cx, cy));
                c.left = std::min(c.left, cx);
                c.top = std::min(c.top, cy);
                c.right = std::max(c.right, cx);
                c.bottom = std::max(c.bottom, cy);
                for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    const int nx = cx + dx;
                    const int ny = cy + dy;
                    if (p.Drawn(nx, ny) && label[p.At(nx, ny)] < 0) {
                        label[p.At(nx, ny)] = id;
                        queue.emplace_back(nx, ny);
                    }
                }
            }
            out.push_back(std::move(c));
        }
    }
    return out;
}

// The family of colour a small sprite's own colours belong to, drawn in Synchro's tone of that family: the colour
// is the sprite's meaning (a hair colour, a bar's fill), its shade is Synchro's.
Colour Family(Colour mean)
{
    const double r = mean.r / 255.0;
    const double g = mean.g / 255.0;
    const double b = mean.b / 255.0;
    const double high = std::max({r, g, b});
    const double low = std::min({r, g, b});
    const double saturation = high <= 0.0 ? 0.0 : (high - low) / high;
    if (saturation < 0.22) {
        return high > 0.75 ? pal.textHot : (high > 0.4 ? pal.textDim : pal.lineSoft);
    }
    double hue = 0.0;
    if (high == r) {
        hue = 60.0 * std::fmod((g - b) / (high - low), 6.0);
    } else if (high == g) {
        hue = 60.0 * ((b - r) / (high - low) + 2.0);
    } else {
        hue = 60.0 * ((r - g) / (high - low) + 4.0);
    }
    if (hue < 0) {
        hue += 360.0;
    }
    if (hue < 15 || hue >= 345) {
        return pal.alarm;
    }
    if (hue < 45) {
        return high < 0.62 ? pal.line : pal.amber; // the original's wood: Synchro's amber
    }
    if (hue < 70) {
        return pal.orange;
    }
    if (hue < 170) {
        return pal.mint;
    }
    if (hue < 200) {
        return Colour{64, 224, 224};
    }
    if (hue < 255) {
        return pal.blue;
    }
    if (hue < 290) {
        return Colour{176, 88, 255};
    }
    return Colour{255, 96, 176};
}

void DrawSprite(Canvas& canvas, const Picture& original, const Component& c)
{
    double r = 0;
    double g = 0;
    double b = 0;
    for (const std::size_t at : c.pixels) {
        r += original.pixels[at].r;
        g += original.pixels[at].g;
        b += original.pixels[at].b;
    }
    const auto n = static_cast<double>(c.pixels.size());
    const Colour family = Family({Byte(r / n), Byte(g / n), Byte(b / n)});
    const bool cell = family.r == pal.line.r && family.g == pal.line.g && family.b == pal.line.b;
    for (const std::size_t at : c.pixels) {
        const int x = static_cast<int>(at % static_cast<std::size_t>(original.width));
        const int y = static_cast<int>(at / static_cast<std::size_t>(original.width));
        if (cell) {
            // the original's dark wood (cells, slots): a plain well, framed once where the variant frames
            const bool edge = !original.Drawn(x, y - 1) || !original.Drawn(x - 1, y) || !original.Drawn(x, y + 1) ||
                              !original.Drawn(x + 1, y);
            canvas.Put(x, y, edge && pal.framed ? pal.line : (edge ? pal.lineSoft : pal.well), kSpriteMaterial);
            continue;
        }
        canvas.Put(x, y, family, kSpriteMaterial); // flat: the kit has no bevels
    }
}

// How far (x, y) is from the shape's edge (its nearest transparent pixel), up to `limit`.
int EdgeDistance(const Picture& shape, int x, int y, int limit)
{
    for (int d = 1; d <= limit; ++d) {
        for (int k = -d; k <= d; ++k) {
            if (!shape.Drawn(x + k, y - d) || !shape.Drawn(x + k, y + d) || !shape.Drawn(x - d, y + k) ||
                !shape.Drawn(x + d, y + k)) {
                return d;
            }
        }
    }
    return limit + 1;
}

} // namespace

// The original's shape with its thin holes filled. The wooden skin draws its grain, grooves and letter outlines in
// pure black, which the game keys out: holes a pixel or two wide that cut a panel into fragments. A transparent area
// that does not reach the bitmap's edge and is either small (under 64 pixels) or nowhere wider than 2 pixels is such
// a hole; a wide window (the map's, a preview's) stays transparent.
Picture WithoutThinHoles(const Picture& original)
{
    Picture shape = original;
    const int w = original.width;
    const int h = original.height;
    std::vector<std::uint8_t> seen(original.pixels.size(), 0);
    std::vector<std::pair<int, int>> region;
    std::vector<std::pair<int, int>> stack;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (original.Drawn(x, y) || seen[original.At(x, y)] != 0) {
                continue;
            }
            region.clear();
            bool border = false;
            stack.emplace_back(x, y);
            seen[original.At(x, y)] = 1;
            while (!stack.empty()) {
                const auto [cx, cy] = stack.back();
                stack.pop_back();
                region.emplace_back(cx, cy);
                border = border || cx == 0 || cy == 0 || cx == w - 1 || cy == h - 1;
                for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    const int nx = cx + dx;
                    const int ny = cy + dy;
                    if (nx >= 0 && ny >= 0 && nx < w && ny < h && !original.Drawn(nx, ny) &&
                        seen[original.At(nx, ny)] == 0) {
                        seen[original.At(nx, ny)] = 1;
                        stack.emplace_back(nx, ny);
                    }
                }
            }
            if (border) {
                continue;
            }
            bool wide = false; // some pixel with its eight neighbours all transparent: at least 3 wide there
            for (const auto& [rx, ry] : region) {
                bool inside = true;
                for (int dy = -1; dy <= 1 && inside; ++dy) {
                    for (int dx = -1; dx <= 1 && inside; ++dx) {
                        inside = !original.Drawn(rx + dx, ry + dy);
                    }
                }
                wide = wide || inside;
            }
            if (region.size() < 64 || !wide) {
                for (const auto& [rx, ry] : region) {
                    shape.opaque[shape.At(rx, ry)] = 1;
                }
            }
        }
    }
    return shape;
}

namespace {

struct Box {
    int left;
    int top;
    int right;
    int bottom;
    bool On(int x, int y) const
    {
        return x >= left && x <= right && y >= top && y <= bottom &&
               (x == left || x == right || y == top || y == bottom);
    }
};

// The panels' wells: each area where the original is clearly darker than its panel, made one clean rectangle (its
// box) when it is box-like and big enough, else left plate: no ragged shapes of the original's shading. A well is
// filled flat in the ground. Original frames it once: neighbouring wells a few pixels apart (a grid's cells) are
// moved to meet on one shared divider in the soft line, the outer sides in the standard line, and no side within 3
// px of the panel's own edge, which the panel's frame already draws (no two parallel lines closer than 4 px).
// Modern and Mono wells are plain insets with no frame: a grid's cells keep the card between them.
void DrawWells(Canvas& canvas, const Picture& shape, const std::vector<std::uint8_t>& dark)
{
    const int w = shape.width;
    const int h = shape.height;
    std::vector<std::uint8_t> seen(dark.size(), 0);
    std::vector<std::pair<int, int>> stack;
    std::vector<Box> boxes;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (dark[shape.At(x, y)] == 0 || seen[shape.At(x, y)] != 0) {
                continue;
            }
            Box box{x, y, x, y};
            std::size_t count = 0;
            stack.emplace_back(x, y);
            seen[shape.At(x, y)] = 1;
            while (!stack.empty()) {
                const auto [cx, cy] = stack.back();
                stack.pop_back();
                ++count;
                box.left = std::min(box.left, cx);
                box.right = std::max(box.right, cx);
                box.top = std::min(box.top, cy);
                box.bottom = std::max(box.bottom, cy);
                for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    const int nx = cx + dx;
                    const int ny = cy + dy;
                    if (nx >= 0 && ny >= 0 && nx < w && ny < h && dark[shape.At(nx, ny)] != 0 &&
                        seen[shape.At(nx, ny)] == 0) {
                        seen[shape.At(nx, ny)] = 1;
                        stack.emplace_back(nx, ny);
                    }
                }
            }
            const int bw = box.right - box.left + 1;
            const int bh = box.bottom - box.top + 1;
            if (count >= 120 && bw >= 10 && bh >= 8 && static_cast<double>(count) >= 0.6 * bw * bh) {
                boxes.push_back(box);
            }
        }
    }
    if (pal.framed) {
        // a grid's cells: neighbours up to 5 px apart meet halfway, on one divider
        for (Box& a : boxes) {
            for (Box& b : boxes) {
                const int overlapY = std::min(a.bottom, b.bottom) - std::max(a.top, b.top);
                const int overlapX = std::min(a.right, b.right) - std::max(a.left, b.left);
                if (b.left > a.right && b.left - a.right <= 6 &&
                    overlapY * 2 > std::min(a.bottom - a.top, b.bottom - b.top)) {
                    a.right = b.left = (a.right + b.left) / 2;
                }
                if (b.top > a.bottom && b.top - a.bottom <= 6 &&
                    overlapX * 2 > std::min(a.right - a.left, b.right - b.left)) {
                    a.bottom = b.top = (a.bottom + b.top) / 2;
                }
            }
        }
    }
    for (const Box& box : boxes) {
        for (int wy = box.top; wy <= box.bottom; ++wy) {
            for (int wx = box.left; wx <= box.right; ++wx) {
                if (canvas.material[shape.At(wx, wy)] == kSpriteMaterial) {
                    continue;
                }
                Colour c = WellAt(wx, wy);
                if (pal.framed && box.On(wx, wy) && EdgeDistance(shape, wx, wy, 3) > 3) {
                    const bool shared = std::count_if(boxes.begin(), boxes.end(),
                                                      [&](const Box& other) { return other.On(wx, wy); }) > 1;
                    c = shared ? pal.lineSoft : pal.line;
                }
                canvas.Put(wx, wy, c, kWellMaterial);
            }
        }
    }
}

// The layout base, redrawn from the original's geometry: each panel (a large drawn area, its thin holes filled) one
// flat block, its wells clean rectangles, its outline one stroke where its drawn pixels end: the standard 1 px line,
// or for a dialog (`dialog`) Original's 2 px accent frame with its glow turned inward (the dialog sits over the map),
// Modern's and Mono's 1 px hairline edge. None of the original's own bevels and grooves are traced: each was two or
// three lines.
void DrawLayout(Canvas& canvas, const Picture& original, bool dialog)
{
    const Picture shape = WithoutThinHoles(original);
    canvas.picture.opaque = shape.opaque;
    std::vector<int> label;
    const std::vector<Component> components = Components(shape, label);
    std::vector<bool> panel(components.size(), false);
    const std::vector<double> soft = Blur(shape, Lumas(shape), 3);
    std::vector<std::uint8_t> dark(shape.pixels.size(), 0);
    for (std::size_t i = 0; i < components.size(); ++i) {
        const Component& c = components[i];
        const int bw = c.right - c.left + 1;
        const int bh = c.bottom - c.top + 1;
        panel[i] = c.pixels.size() >= 700 || (bw > 40 && bh > 40);
        if (!panel[i]) {
            DrawSprite(canvas, shape, c);
            continue;
        }
        // The panel's wells: where the original is clearly darker than the panel's own middle brightness.
        std::array<int, 256> histogram{};
        for (const std::size_t at : c.pixels) {
            ++histogram[static_cast<std::size_t>(std::clamp(soft[at], 0.0, 255.0))];
        }
        int median = 0;
        for (int seen = 0; median < 255; ++median) {
            seen += histogram[static_cast<std::size_t>(median)];
            if (seen * 2 >= static_cast<int>(c.pixels.size())) {
                break;
            }
        }
        for (const std::size_t at : c.pixels) {
            const int x = static_cast<int>(at % static_cast<std::size_t>(shape.width));
            const int y = static_cast<int>(at / static_cast<std::size_t>(shape.width));
            canvas.Put(x, y, PlateAt(x, y), kPlateMaterial);
            dark[at] = soft[at] < median - 22 ? 1 : 0;
        }
    }
    DrawWells(canvas, shape, dark);
    for (std::size_t i = 0; i < components.size(); ++i) {
        if (!panel[i]) {
            continue;
        }
        for (const std::size_t at : components[i].pixels) {
            const int x = static_cast<int>(at % static_cast<std::size_t>(shape.width));
            const int y = static_cast<int>(at / static_cast<std::size_t>(shape.width));
            const int d = EdgeDistance(shape, x, y, 4);
            if (dialog && pal.framed) {
                if (d <= 2) {
                    canvas.Put(x, y, pal.lineHi, kLineMaterial);
                } else if (d == 3) {
                    canvas.Put(x, y, pal.glow1, kLineMaterial);
                } else if (d == 4) {
                    canvas.Put(x, y, pal.glow2, kLineMaterial);
                }
            } else if (d == 1) {
                canvas.Put(x, y, pal.line, kLineMaterial);
            }
        }
    }
}

// ----- The other bases.

// A frame: one stroke, `thickness` px, in `colour`, round the rectangle.
void FrameRect(Canvas& canvas, int x0, int y0, int w, int h, int thickness, Colour colour)
{
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            if (std::min({x - x0, y - y0, x0 + w - 1 - x, y0 + h - 1 - y}) < thickness) {
                canvas.Put(x, y, colour, kOpMaterial);
            }
        }
    }
}

void DrawPlain(Canvas& canvas)
{
    for (int y = 0; y < canvas.height(); ++y) {
        for (int x = 0; x < canvas.width(); ++x) {
            const bool edge = !canvas.Drawn(x - 1, y) || !canvas.Drawn(x + 1, y) || !canvas.Drawn(x, y - 1) ||
                              !canvas.Drawn(x, y + 1);
            canvas.Put(x, y, edge ? pal.line : PlateAt(x, y), edge ? kLineMaterial : kPlateMaterial);
        }
    }
}

// A hazard band in page coordinates (so its phase lines up across bitmaps). Original: 6 px light and 6 px dark
// stripes on a 2:1 slope (two rows per pixel across), a 1 px accent rule above and below when `rules`; with `alarm`,
// 45 degree red and ground stripes 4 px each. Modern and Mono: a hatch, 1 px lines at 45 degrees every 6 px on the
// card (red with `alarm`), a 1 px hairline rule under it when `rules`.
void HazardBand(Canvas& canvas, int x0, int y0, int w, int h, bool alarm, bool rules)
{
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            const bool top = rules && y == y0;
            const bool bottom = rules && y == y0 + h - 1;
            Colour c;
            if (pal.framed) {
                if (top || bottom) {
                    c = pal.amber;
                } else if (alarm) {
                    c = ((x + y) / 4) % 2 == 0 ? pal.alarm : pal.ground;
                } else {
                    c = ((2 * x + y) / 12) % 2 == 0 ? pal.orange : pal.stripeDark;
                }
            } else if (bottom) {
                c = pal.line;
            } else {
                c = (x + y) % 6 == 0 ? (alarm ? pal.alarm : pal.orange) : pal.stripeDark;
            }
            canvas.Put(x, y, c, kOpMaterial);
        }
    }
}

// The flat-topped honeycomb of the title's field: cells `kCell` px across their flats. The cell holding (x, y), as
// its column and row, and whether (x, y) lies on a cell's 1 px edge.
constexpr double kCellRadius = 16.0 / 1.7320508;
struct HexCell {
    int col;
    int row;
    bool edge;
};
HexCell CellAt(double x, double y)
{
    const double r = kCellRadius;
    const double apothem = r * std::sqrt(3.0) / 2.0;
    const double colStep = r * 1.5;
    int bestCol = 0;
    int bestRow = 0;
    double best = 1e9;
    double second = 1e9;
    const auto col = static_cast<int>(std::floor(x / colStep));
    for (int c = col - 1; c <= col + 2; ++c) {
        const double offset = (c % 2 != 0) ? apothem : 0.0;
        const auto row = static_cast<int>(std::floor((y - offset) / (2.0 * apothem)));
        for (int k = row - 1; k <= row + 2; ++k) {
            const double cx = colStep * c;
            const double cy = offset + 2.0 * apothem * k;
            const double dx = std::abs(x - cx);
            const double dy = std::abs(y - cy);
            const double d = std::max(dy, dy * 0.5 + dx * std::sqrt(3.0) / 2.0); // a flat-topped hexagon's distance
            if (d < best) {
                second = best;
                best = d;
                bestCol = c;
                bestRow = k;
            } else if (d < second) {
                second = d;
            }
        }
    }
    return {bestCol, bestRow, second - best < 1.0};
}

// Cells apart in the flat-topped honeycomb (offset columns).
int CellDistance(int c0, int r0, int c1, int r1)
{
    const auto cube = [](int c, int r) {
        const int x = c;
        const int z = r - (c - (c & 1)) / 2;
        return std::array<int, 3>{x, z, -x - z};
    };
    const auto a = cube(c0, r0);
    const auto b = cube(c1, r1);
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}

// A title screen: the ground, a hazard band (Original) or hatch strip (Modern, Mono) at the top and the bottom, and
// one field panel on the right: a honeycomb of thin lines in three bands, fading out near the panel's edge, tick
// rulers inside its left and right sides, and one lit cluster of cells (7 hot, a ring of 12, part of an outer ring).
// Original frames the panel in the standard line; Modern and Mono make it a card. Each variant moves the cluster.
void DrawScene(Canvas& canvas, int variant)
{
    // The whole screen: the game draws a title screen first, over nothing, so the original's black outlines (holes
    // in its mask) are no layout of its own and are filled.
    std::fill(canvas.picture.opaque.begin(), canvas.picture.opaque.end(), std::uint8_t{1});
    const int w = canvas.width();
    const int h = canvas.height();
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            canvas.Put(x, y, pal.ground, kOpMaterial);
        }
    }
    const int band = pal.framed ? 10 : 8;
    HazardBand(canvas, 0, 0, w, band, false, true);
    HazardBand(canvas, 0, h - band, w, band, false, true);
    // the field panel
    const int px0 = w * 38 / 100;
    const int py0 = band + h / 8;
    const int px1 = w - w / 40;
    const int py1 = h - band - h / 6;
    const HexCell hit =
        CellAt(px0 + (px1 - px0) * (0.30 + 0.10 * (variant % 5)), py0 + (py1 - py0) * (0.35 + 0.12 * (variant % 3)));
    for (int y = py0; y < py1; ++y) {
        for (int x = px0; x < px1; ++x) {
            const int fromEdge = std::min({x - px0, y - py0, px1 - 1 - x, py1 - 1 - y});
            Colour c = pal.framed ? pal.ground : pal.plate;
            if (pal.framed && fromEdge == 0) {
                canvas.Put(x, y, pal.line, kOpMaterial);
                continue;
            }
            const HexCell cell = CellAt(x + 0.5, y + 0.5);
            const int apart = CellDistance(cell.col, cell.row, hit.col, hit.row);
            const bool outer = apart == 2 && (cell.col + 2 * cell.row) % 3 != 0; // part of the outer ring
            if (apart <= 2 && (apart < 2 || outer) && fromEdge > 4) {
                // the lit cluster: flat fills, each cell's outline left in the ground so the cells stay apart
                c = cell.edge ? c : (apart == 0 ? pal.hitHot : (apart == 1 ? pal.hitRing : pal.hitOuter));
            } else if (cell.edge) {
                const int third = (y - py0) * 3 / std::max(1, py1 - py0);
                Colour line = third == 0 ? pal.fieldTop : (third == 1 ? pal.fieldMid : pal.fieldLow);
                if (!pal.framed) {
                    line = (y - py0) * 4 < (py1 - py0) ? pal.fieldTop : pal.fieldMid;
                }
                // the vignette: the lines fade out within 24 px of the panel's edge, in two steps
                c = fromEdge < 12 ? c : (fromEdge < 24 ? Mix(c, line, 0.5) : line);
            }
            canvas.Put(x, y, c, kOpMaterial);
        }
    }
    // tick rulers inside the panel's left and right sides
    for (const int rx : {px0 + 5, px1 - 6}) {
        const int dir = rx < (px0 + px1) / 2 ? 1 : -1;
        for (int y = py0 + 8; y < py1 - 8; ++y) {
            const int tick = ((y - py0) % 40 == 0) ? 5 : (((y - py0) % 8 == 0) ? 2 : 0);
            for (int k = 0; k <= tick; ++k) {
                canvas.Put(rx + dir * k, y, pal.lineSoft, kOpMaterial);
            }
        }
    }
}

// An illustration (a title screen's character): a flat silhouette over the field panel, its outline one stroke in
// the standard line (Original), or a flat card-grey shape with no outline (Modern, Mono).
void DrawHologram(Canvas& canvas, const Picture& original)
{
    for (int y = 0; y < canvas.height(); ++y) {
        for (int x = 0; x < canvas.width(); ++x) {
            if (!original.Drawn(x, y)) {
                continue;
            }
            const bool edge = !original.Drawn(x - 1, y) || !original.Drawn(x + 1, y) || !original.Drawn(x, y - 1) ||
                              !original.Drawn(x, y + 1);
            Colour c = pal.framed ? pal.plate : Hex(0x212121);
            if (edge && pal.framed) {
                c = pal.line;
            }
            canvas.Put(x, y, c, kOpMaterial);
        }
    }
}

// The crescent emblem's place: a hexagonal badge, its edge one accent stroke, a flat red crescent inside.
void DrawEmblem(Canvas& canvas)
{
    const int w = canvas.width();
    const int h = canvas.height();
    const double cx = w / 2.0;
    const double cy = h / 2.0;
    const double radius = h * 0.46;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            Colour c = PlateAt(x, y);
            const double dx = std::abs(x + 0.5 - cx);
            const double dy = std::abs(y + 0.5 - cy);
            const double hex = std::max(dy * 2.0 / std::sqrt(3.0), dx + dy / std::sqrt(3.0)) - radius;
            if (hex < 0) {
                c = hex > -1.5 ? pal.lineHi : WellAt(x, y);
            }
            const double ox = x + 0.5 - cx;
            const double oy = y + 0.5 - cy;
            const double outer = std::sqrt(ox * ox + oy * oy);
            const double inner = std::sqrt((ox - radius * 0.28) * (ox - radius * 0.28) + oy * oy);
            if (outer < radius * 0.66 && inner > radius * 0.56) {
                c = pal.alarm;
            }
            canvas.Put(x, y, c, kOpMaterial);
        }
    }
    FrameRect(canvas, 0, 0, w, h, 1, pal.line);
}

// ----- Operations.

// A hazard strip in an operation's rectangle: Original's 6 px stripes (with no rules when it is short), Modern's
// and Mono's hatch.
void DrawStripes(Canvas& canvas, const Op& op, bool alarm)
{
    HazardBand(canvas, op.x, op.y, op.w, op.h, alarm, op.h >= 8);
}

// A well: the ground, framed once in the standard line (Original) or a plain inset (Modern, Mono).
void DrawWell(Canvas& canvas, int x0, int y0, int w, int h)
{
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            const bool edge = x == x0 || y == y0 || x == x0 + w - 1 || y == y0 + h - 1;
            canvas.Put(x, y, edge && pal.framed ? pal.line : WellAt(x, y), kOpMaterial);
        }
    }
}

// A key, square: 0 normal, 1 hover (the kit's primary look), 2 pressed. Original: the strip's fill framed in 1 px
// accent; lit, an accent fill. Modern and Mono: a card-2 block with no frame; lit, the accent's block. The label
// does not move between the states: only fill and ink change.
void DrawButton(Canvas& canvas, int x0, int y0, int w, int h, int state)
{
    const Colour fill = state == 1 ? pal.amber : (state == 2 ? pal.amberDeep : pal.key);
    const Colour rim = state == 0 && pal.framed ? pal.amber : fill;
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            const int d = std::min({x - x0, y - y0, x0 + w - 1 - x, y0 + h - 1 - y});
            canvas.Put(x, y, d == 0 ? rim : fill, kOpMaterial);
        }
    }
}

// A grid of cells (OpKind::kGrid): `columns` by `rows` cells in the rectangle, its lines at even steps. Original:
// one outer frame in the standard line, the dividers shared between cells in the soft line, the cells the plain
// ground. Modern and Mono: no lines; each cell an inset of the ground, the card's 1 px between them.
void DrawCells(Canvas& canvas, const Op& op)
{
    const int columns = std::max(1, op.a);
    const int rows = std::max(1, op.b);
    const auto onLine = [](int at, int from, int size, int count) {
        for (int k = 0; k <= count; ++k) {
            if (at == from + (size - 1) * k / count) {
                return true;
            }
        }
        return false;
    };
    for (int y = op.y; y < op.y + op.h; ++y) {
        for (int x = op.x; x < op.x + op.w; ++x) {
            const bool outer = x == op.x || y == op.y || x == op.x + op.w - 1 || y == op.y + op.h - 1;
            const bool divider = onLine(x, op.x, op.w, columns) || onLine(y, op.y, op.h, rows);
            Colour c = pal.well;
            if (pal.framed) {
                c = outer ? pal.line : (divider ? pal.lineSoft : pal.well);
            } else if (divider) {
                c = pal.plate;
            }
            canvas.Put(x, y, c, kOpMaterial);
        }
    }
}

// A header strip (OpKind::kHeader): Original the strip's fill with a 1 px standard line along its bottom; Modern and
// Mono the plain card (a title there sits on the card, with no strip).
void DrawHeader(Canvas& canvas, const Op& op)
{
    for (int y = op.y; y < op.y + op.h; ++y) {
        for (int x = op.x; x < op.x + op.w; ++x) {
            Colour c = pal.plate;
            if (pal.framed) {
                c = y == op.y + op.h - 1 ? pal.line : pal.strip;
            }
            canvas.Put(x, y, c, kOpMaterial);
        }
    }
}

// ----- Scroll bars. Original: a channel of the ground between two soft 1 px lines; the thumb an ink block framed
// in accent, 2 px in from the channel's sides; the end keys squares framed in the standard line with a 1 px ink
// chevron, lit (pressed) an accent fill with a dark chevron. Modern and Mono: no channel, a hairline down the middle
// on the card; the thumb a 4 px accent bar with a 1 px card halo; the end keys a bare chevron in muted ink (white
// when pressed).

void DrawArrowKey(Canvas& canvas, int x0, int y0, int w, int h, bool up, bool pressed, bool own)
{
    const auto put = [&](int x, int y, Colour c) {
        if (own) {
            canvas.Ink(x, y, c);
        } else {
            canvas.Put(x, y, c, kOpMaterial);
        }
    };
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            const int d = std::min({x - x0, y - y0, x0 + w - 1 - x, y0 + h - 1 - y});
            Colour c = pal.framed ? pal.ground : pal.plate;
            if (pal.framed) {
                c = pressed ? pal.amber : (d == 0 ? pal.line : pal.ground);
            }
            put(x, y, c);
        }
    }
    // the chevron: 7 wide, 4 tall, 1 px strokes
    const int cx = x0 + w / 2;
    const int cy = y0 + (h - 4) / 2;
    const Colour ink = pal.framed ? (pressed ? pal.amberInk : pal.textHot) : (pressed ? pal.textHot : pal.textDim);
    for (int row = 0; row < 4; ++row) {
        const int spread = up ? row : 3 - row;
        put(cx - spread, cy + row, ink);
        put(cx + spread, cy + row, ink);
    }
}

void DrawTrack(Canvas& canvas, int x0, int y0, int w, int h, bool own)
{
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            Colour c = pal.framed ? pal.ground : pal.plate;
            if (pal.framed && (x == x0 || x == x0 + w - 1)) {
                c = pal.lineSoft;
            } else if (!pal.framed && x == x0 + w / 2) {
                c = pal.groove;
            }
            if (own) {
                canvas.Ink(x, y, c);
            } else {
                canvas.Put(x, y, c, kOpMaterial);
            }
        }
    }
}

void DrawThumb(Canvas& canvas, int x0, int y0, int w, int h, bool horizontal)
{
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            const int across = horizontal ? y - y0 : x - x0;
            const int size = horizontal ? h : w;
            const int along = horizontal ? x - x0 : y - y0;
            const int length = horizontal ? w : h;
            Colour c;
            if (pal.framed) {
                // 2 px of channel each side, then the accent frame round the ink block
                const int inset = size >= 10 ? 2 : 0;
                const int d = std::min({across - inset, size - 1 - inset - across, along, length - 1 - along});
                c = d < 0 ? pal.ground : (d == 0 ? pal.amber : pal.textHot);
            } else {
                // the 4 px bar in the middle, a 1 px halo of the card round it
                const int left = (size - 4) / 2;
                const bool bar = across >= left && across < left + 4 && along >= 1 && along < length - 1;
                c = bar ? pal.amber : pal.plate;
            }
            canvas.Ink(x, y, c);
        }
    }
}

// A whole scroll bar painted into a panel, 16 wide: the up key at the top, the down key at the bottom, the track
// between.
void DrawScroll(Canvas& canvas, const Op& op)
{
    constexpr int kKey = 15;
    DrawTrack(canvas, op.x, op.y + kKey, op.w, op.h - 2 * kKey, false);
    DrawArrowKey(canvas, op.x, op.y, op.w, kKey, true, false, false);
    DrawArrowKey(canvas, op.x, op.y + op.h - kKey, op.w, kKey, false, false, false);
}

// ----- Type: the kit's faces (SkinGlyphs.cpp), antialiased onto the fill under them.

const GlyphFaceData* GlyphOf(const GlyphFace& face, char c)
{
    const char want = face.capsOnly ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
    for (std::size_t i = 0; i < face.count; ++i) {
        if (face.glyphs[i].c == want) {
            return &face.glyphs[i];
        }
    }
    return nullptr;
}

int TextWidth(const std::string& text, const GlyphFace& face)
{
    int width64 = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const GlyphFaceData* g = GlyphOf(face, text[i]);
        width64 += (g != nullptr ? g->advance64 : 0) + (i + 1 < text.size() ? face.tracking * 64 : 0);
    }
    return (width64 + 32) / 64;
}

// The text as a variant sets it: Modern and Mono put names, rows and field labels (`row`) in sentence case, the
// first letter of the text and of each sentence a capital, the rest small; keys and titles stay capitals.
std::string Cased(const std::string& text, bool row)
{
    if (!row || !pal.sentenceCase) {
        return text;
    }
    std::string out = text;
    bool start = true;
    for (char& c : out) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalpha(u) != 0) {
            c = static_cast<char>(start ? std::toupper(u) : std::tolower(u));
            start = false;
        } else if (c == '.' || c == '?' || c == '!') {
            start = true;
        }
    }
    return out;
}

// The original's lettering often has black outlines, holes in its mask in the shape of its letters. Inside a text's
// rectangle (and a margin), a transparent area that does not reach past it is such a hole: it is filled, so none of
// the original's letters show through the new ones.
constexpr int kHoleMargin = 3;
void FillLetterHoles(Canvas& canvas, const Op& op)
{
    const int x0 = op.x - kHoleMargin;
    const int y0 = op.y - kHoleMargin;
    const int x1 = op.x + op.w + kHoleMargin;
    const int y1 = op.y + op.h + kHoleMargin;
    std::vector<std::uint8_t> seen(canvas.picture.pixels.size(), 0);
    std::vector<std::pair<int, int>> hole;
    std::vector<std::pair<int, int>> stack;
    for (int y = op.y; y < op.y + op.h; ++y) {
        for (int x = op.x; x < op.x + op.w; ++x) {
            if (x < 0 || y < 0 || x >= canvas.width() || y >= canvas.height() || canvas.Drawn(x, y) ||
                seen[canvas.picture.At(x, y)] != 0) {
                continue;
            }
            hole.clear();
            bool enclosed = true;
            stack.emplace_back(x, y);
            seen[canvas.picture.At(x, y)] = 1;
            while (!stack.empty()) {
                const auto [cx, cy] = stack.back();
                stack.pop_back();
                hole.emplace_back(cx, cy);
                for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    const int nx = cx + dx;
                    const int ny = cy + dy;
                    if (nx < 0 || ny < 0 || nx >= canvas.width() || ny >= canvas.height()) {
                        enclosed = false; // open to the bitmap's edge
                        continue;
                    }
                    if (canvas.Drawn(nx, ny) || seen[canvas.picture.At(nx, ny)] != 0) {
                        continue;
                    }
                    if (nx < x0 || ny < y0 || nx >= x1 || ny >= y1) {
                        enclosed = false;
                        continue;
                    }
                    seen[canvas.picture.At(nx, ny)] = 1;
                    stack.emplace_back(nx, ny);
                }
            }
            if (!enclosed) {
                continue;
            }
            // the hole takes what its edge is: a key's fill where an operation drew round it, else the plate
            std::size_t edge = canvas.picture.pixels.size();
            for (const auto& [hx, hy] : hole) {
                for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    if (edge == canvas.picture.pixels.size() && canvas.Drawn(hx + dx, hy + dy)) {
                        edge = canvas.picture.At(hx + dx, hy + dy);
                    }
                }
            }
            const bool onOp = edge < canvas.picture.pixels.size() && canvas.material[edge] == kOpMaterial;
            for (const auto& [hx, hy] : hole) {
                const std::size_t at = canvas.picture.At(hx, hy);
                canvas.picture.opaque[at] = 1;
                canvas.picture.pixels[at] = onOp ? canvas.under[edge] : PlateAt(hx, hy);
                canvas.material[at] = onOp ? kOpMaterial : kPlateMaterial;
                canvas.under[at] = canvas.picture.pixels[at];
            }
        }
    }
}

// The roles a text's size asks for, largest first: a 0 the largest that fits, 1 Label (small), 2 Button (large), 3
// Heading (huge), 4 Micro, 5 Display. A role too big for the rectangle steps down to the next.
std::vector<TypeRole> RolesFor(int size, bool row)
{
    const TypeRole label = row ? TypeRole::kBody : TypeRole::kLabel;
    switch (size) {
    case 1:
        return {label, TypeRole::kMicro};
    case 2:
        return {TypeRole::kButton, label, TypeRole::kMicro};
    case 3:
        return {TypeRole::kHeading, TypeRole::kButton, label, TypeRole::kMicro};
    case 4:
        return {TypeRole::kMicro};
    case 5:
        return {TypeRole::kDisplay, TypeRole::kHeading, TypeRole::kButton, label, TypeRole::kMicro};
    default:
        return {TypeRole::kHeading, TypeRole::kButton, label, TypeRole::kMicro};
    }
}

// Text in an operation's rectangle (OpKind::kText): a: the size (RolesFor); b: the ink (0 the caption colour, 1 the
// ink, 2 muted, 3 alarm, 4 mint, 5 magenta, 6 blue, 7 steel, 8 yellow, 9 cyan), + 10 also clears sprites under it,
// + 20 the letters are the bitmap's own shape; c: 0 centre, 1 left, 2 right, + 10 a name, row or field label (sentence
// case in Modern and Mono), + 20 in the variant's accent (b then ignored).
void DrawText(Canvas& canvas, const Op& op, const Colour* inkOverride = nullptr)
{
    const bool row = op.c % 20 >= 10;
    if (op.c >= 20 && inkOverride == nullptr) {
        inkOverride = &pal.amber;
    }
    const std::string text = Cased(op.text, row);
    const std::vector<TypeRole> roles = RolesFor(op.a, row);
    const GlyphFace* face = &Face(roles.back(), drawing);
    for (const TypeRole role : roles) {
        const GlyphFace& f = Face(role, drawing);
        if (TextWidth(text, f) <= op.w && f.cap <= op.h) {
            face = &f;
            break;
        }
    }
    // The rectangle back to what lies under the text: an operation's drawing, else the plate or the well its pixels
    // mostly are; then the letters.
    int wells = 0;
    int plates = 0;
    int lit = 0; // an operation's lit fill (a lit key): the letters are then dark, like ink on an accent key
    for (int y = op.y; y < op.y + op.h; ++y) {
        for (int x = op.x; x < op.x + op.w; ++x) {
            if (canvas.Drawn(x, y)) {
                const std::size_t at = canvas.picture.At(x, y);
                const std::uint8_t m = canvas.material[at];
                wells += m == kWellMaterial ? 1 : 0;
                plates += m == kPlateMaterial ? 1 : 0;
                lit += m == kOpMaterial && Luma(canvas.under[at]) > 90.0 ? 1 : 0;
            }
        }
    }
    const bool onFill = lit * 2 > op.w * op.h;
    const bool ownShape = op.b >= 20;
    if (!ownShape) {
        FillLetterHoles(canvas, op);
    }
    for (int y = op.y; y < op.y + op.h; ++y) {
        for (int x = op.x; x < op.x + op.w; ++x) {
            if (!canvas.Drawn(x, y)) {
                continue;
            }
            const std::size_t at = canvas.picture.At(x, y);
            const std::uint8_t m = canvas.material[at];
            if (ownShape) {
                canvas.picture.opaque[at] = 0;
                canvas.picture.pixels[at] = Colour{};
            } else if (m == kOpMaterial) {
                canvas.picture.pixels[at] = canvas.under[at];
            } else {
                canvas.Put(x, y, wells > plates ? WellAt(x, y) : PlateAt(x, y),
                           wells > plates ? kWellMaterial : kPlateMaterial);
            }
        }
    }
    const std::array<Colour, 10> inks{
        pal.text, pal.textHot,           pal.textDim,          pal.alarm,           pal.mint, Colour{255, 96, 200},
        pal.blue, Colour{190, 180, 176}, Colour{255, 214, 64}, Colour{64, 224, 224}};
    const Colour ink =
        inkOverride != nullptr ? *inkOverride : (onFill ? pal.amberInk : inks[static_cast<std::size_t>(op.b % 10)]);
    const int textWidth = TextWidth(text, *face);
    int pen = op.x + (op.w - textWidth) / 2;
    if (op.c % 10 == 1) {
        pen = op.x + 1;
    } else if (op.c % 10 == 2) {
        pen = op.x + op.w - 1 - textWidth;
    }
    const int capTop = op.y + (op.h - face->cap) / 2; // the capitals centred, rounded up
    std::vector<std::pair<int, int>> inked;
    int pen64 = pen * 64;
    for (const char c : text) {
        const GlyphFaceData* g = GlyphOf(*face, c);
        if (g == nullptr) {
            continue;
        }
        const int at0 = (pen64 + 32) / 64;
        const int rows = g->width > 0 ? static_cast<int>(std::char_traits<char>::length(g->rows)) / g->width : 0;
        for (int r = 0; r < rows; ++r) {
            for (int k = 0; k < g->width; ++k) {
                const int level = GlyphLevel(g->rows[r * g->width + k]);
                const int x = at0 + g->left + k;
                const int y = capTop + g->top + r;
                if (level == 0 || x < 0 || y < 0 || x >= canvas.width() || y >= canvas.height()) {
                    continue;
                }
                if (ownShape) {
                    // over the map: its own shape, outlined in the ground so it reads on anything; a partly
                    // covered pixel is the ink on that ground (a 1-bit cut drops the half-covered bowls of R, O, A)
                    if (level >= 3) {
                        canvas.Ink(x, y, level >= 12 ? ink : Mix(pal.shade, ink, level / 15.0));
                        inked.emplace_back(x, y);
                    }
                } else if (canvas.Drawn(x, y)) {
                    const std::size_t at = canvas.picture.At(x, y);
                    canvas.picture.pixels[at] = Mix(canvas.picture.pixels[at], ink, level / 15.0);
                }
            }
        }
        pen64 += g->advance64 + face->tracking * 64;
    }
    if (ownShape) {
        std::vector<std::uint8_t> isInk(canvas.picture.pixels.size(), 0);
        for (const auto& [x, y] : inked) {
            isInk[canvas.picture.At(x, y)] = 1;
        }
        for (const auto& [x, y] : inked) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if (nx >= 0 && ny >= 0 && nx < canvas.width() && ny < canvas.height() &&
                        isInk[canvas.picture.At(nx, ny)] == 0) {
                        canvas.Ink(nx, ny, pal.shade);
                    }
                }
            }
        }
    }
}

void DrawIcon(Canvas& canvas, const Op& op)
{
    const std::string name = op.text; // named: the rows are the table's, not a temporary's
    const std::vector<std::string>& rows = IconRows(name);
    if (op.b == 0) {
        DrawButton(canvas, op.x, op.y, op.w, op.h, op.a);
    }
    if (rows.empty()) {
        return;
    }
    const int ih = static_cast<int>(rows.size());
    const int iw = static_cast<int>(rows[0].size());
    const int x0 = op.x + (op.w - iw) / 2;
    const int y0 = op.y + (op.h - ih) / 2;
    const bool onFill = op.b == 0 && op.a == 1; // on a lit key: dark
    const Colour body = onFill ? pal.amberInk : pal.text;
    for (int y = 0; y <= ih; ++y) {
        for (int x = 0; x <= iw; ++x) {
            const auto at = [&](int cx, int cy) {
                return cx >= 0 && cy >= 0 && cx < iw && cy < ih
                           ? rows[static_cast<std::size_t>(cy)][static_cast<std::size_t>(cx)]
                           : '.';
            };
            const char here = at(x, y);
            if (here == '#') {
                canvas.Paint(x0 + x, y0 + y, body);
            } else if (here == '+') {
                canvas.Paint(x0 + x, y0 + y, onFill ? pal.amberInk : pal.alarm); // flat: no drop shadow
            }
        }
    }
}

// The drawn areas inside the rectangle, by rows from the top, then left to right.
std::vector<std::vector<Component>> AreasByRow(const Picture& picture, const Op& op)
{
    std::vector<int> label;
    std::vector<Component> inside;
    for (Component& c : Components(picture, label)) {
        if (c.pixels.size() >= 40 && c.left >= op.x && c.top >= op.y && c.right < op.x + op.w &&
            c.bottom < op.y + op.h) {
            inside.push_back(std::move(c));
        }
    }
    std::sort(inside.begin(), inside.end(), [](const Component& a, const Component& b) { return a.top < b.top; });
    std::vector<std::vector<Component>> rows;
    for (Component& c : inside) {
        if (rows.empty() ||
            c.top > rows.back().front().top + (rows.back().front().bottom - rows.back().front().top) / 2) {
            rows.emplace_back();
        }
        rows.back().push_back(std::move(c));
    }
    for (std::vector<Component>& row : rows) {
        std::sort(row.begin(), row.end(), [](const Component& a, const Component& b) { return a.left < b.left; });
    }
    return rows;
}

std::vector<std::string> Split(const std::string& text)
{
    std::vector<std::string> out(1);
    for (const char c : text) {
        if (c == '|') {
            out.emplace_back();
        } else {
            out.back() += c;
        }
    }
    return out;
}

void DrawGrid(Canvas& canvas, const Op& op, bool icons)
{
    const std::vector<std::string> labels = Split(op.text);
    std::vector<std::vector<Component>> rows = AreasByRow(canvas.picture, op);
    const std::size_t columns = op.a == 2 ? 2 : 1;
    bool separate = rows.size() == labels.size();
    for (const std::vector<Component>& row : rows) {
        separate = separate && row.size() == columns;
    }
    if (!separate) {
        // the buttons touch: the rectangle split evenly, each button where its cell's drawn pixels are
        rows.assign(labels.size(), {});
        const int cellW = op.w / static_cast<int>(columns);
        const int cellH = op.h / static_cast<int>(labels.size());
        for (std::size_t r = 0; r < labels.size(); ++r) {
            for (std::size_t k = 0; k < columns; ++k) {
                Component c;
                const int cx = op.x + static_cast<int>(k) * cellW;
                const int cy = op.y + static_cast<int>(r) * cellH;
                for (int y = cy; y < cy + cellH; ++y) {
                    for (int x = cx; x < cx + cellW; ++x) {
                        if (canvas.Drawn(x, y)) {
                            c.left = std::min(c.left, x);
                            c.top = std::min(c.top, y);
                            c.right = std::max(c.right, x);
                            c.bottom = std::max(c.bottom, y);
                        }
                    }
                }
                if (c.right >= c.left) {
                    rows[r].push_back(std::move(c));
                }
            }
        }
    }
    // One size of lettering for the whole set (one key size a screen): the largest of Heading, Button and Label
    // every label fits at.
    int size = 3;
    for (std::size_t r = 0; r < rows.size() && r < labels.size() && !icons; ++r) {
        for (const Component& c : rows[r]) {
            const int w = c.right - c.left + 1;
            const int h = c.bottom - c.top + 1;
            const int inset = ButtonInset(w, h);
            while (size > 1) {
                const GlyphFace& face = Face(size == 3 ? TypeRole::kHeading : TypeRole::kButton, drawing);
                if (TextWidth(labels[r], face) <= w - 2 * inset && face.cap <= h - 4) {
                    break;
                }
                --size;
            }
        }
    }
    for (std::size_t r = 0; r < rows.size() && r < labels.size(); ++r) {
        for (std::size_t k = 0; k < rows[r].size(); ++k) {
            const Component& c = rows[r][k];
            // a: 1 one column, 2 two (the second the hover state), 3 one column in the hover state
            const int state = op.a == 3 || (op.a == 2 && k % 2 == 1) ? 1 : 0;
            const int w = c.right - c.left + 1;
            const int h = c.bottom - c.top + 1;
            if (icons) {
                DrawIcon(canvas, Op{OpKind::kIcon, c.left, c.top, w, h, labels[r].c_str(), state});
                continue;
            }
            DrawButton(canvas, c.left, c.top, w, h, state);
            const int inset = ButtonInset(w, h);
            DrawText(canvas, Op{OpKind::kText, c.left + inset, c.top + 2, w - 2 * inset, h - 4, labels[r].c_str(), size,
                                state == 1 ? 1 : 0});
        }
    }
}

// The game's name as the title's wordmark: a flat red crescent, "ENDLESS" in the ink above "ONLINE" in the accent
// (Mono: muted), both in the Display face.
void DrawLogo(Canvas& canvas, const Op& op)
{
    const int r = op.h / 2 - 1;
    const double cx = op.x + r + 1;
    const double cy = op.y + op.h / 2.0;
    for (int y = op.y; y < op.y + op.h; ++y) {
        for (int x = op.x; x < op.x + 2 * r + 2; ++x) {
            const double outer = std::hypot(x + 0.5 - cx, y + 0.5 - cy);
            const double inner = std::hypot(x + 0.5 - cx - r * 0.35, y + 0.5 - cy + r * 0.1);
            if (outer < r && inner > r * 0.78) {
                canvas.Put(x, y, pal.alarm, kOpMaterial);
            }
        }
    }
    const int textX = op.x + 2 * r + 6;
    const Op name{OpKind::kText, textX, op.y + 2, op.w - (textX - op.x), op.h / 2 - 2, "ENDLESS", 5, 11, 1};
    DrawText(canvas, name, &pal.textHot);
    const Colour second = pal.grey ? pal.textDim : pal.amber;
    const Op line{OpKind::kText, textX, op.y + op.h / 2, op.w - (textX - op.x), op.h / 2 - 2, "ONLINE", 5, 10, 1};
    DrawText(canvas, line, &second);
}

// ----- Sprite sheets drawn new: pieces of pixel art, filled markers and the emotes.

// The rectangle made transparent.
void Erase(Canvas& canvas, int x0, int y0, int w, int h)
{
    for (int y = std::max(0, y0); y < std::min(canvas.height(), y0 + h); ++y) {
        for (int x = std::max(0, x0); x < std::min(canvas.width(), x0 + w); ++x) {
            const std::size_t at = canvas.picture.At(x, y);
            canvas.picture.opaque[at] = 0;
            canvas.picture.pixels[at] = Colour{};
            canvas.material[at] = kSpriteMaterial;
        }
    }
}

// A piece of art at x, y; 'X' takes the colour `tint`. No outline here (Outline adds it).
void Art(Canvas& canvas, const std::string& name, int x0, int y0, Colour tint)
{
    const std::vector<std::string>& rows = ArtRows(name);
    for (std::size_t r = 0; r < rows.size(); ++r) {
        for (std::size_t c = 0; c < rows[r].size(); ++c) {
            Colour colour;
            if (rows[r][c] == 'X') {
                colour = tint;
            } else if (!ArtColour(rows[r][c], colour)) {
                continue;
            }
            canvas.Ink(x0 + static_cast<int>(c), y0 + static_cast<int>(r), colour);
        }
    }
}

// Near-black round everything drawn in the rectangle: each transparent pixel touching a drawn one (of the eight
// round it) is outlined, so a sprite reads on any ground.
void Outline(Canvas& canvas, int x0, int y0, int w, int h)
{
    std::vector<std::pair<int, int>> rim;
    for (int y = std::max(0, y0); y < std::min(canvas.height(), y0 + h); ++y) {
        for (int x = std::max(0, x0); x < std::min(canvas.width(), x0 + w); ++x) {
            if (canvas.Drawn(x, y)) {
                continue;
            }
            bool touches = false;
            for (int dy = -1; dy <= 1 && !touches; ++dy) {
                for (int dx = -1; dx <= 1 && !touches; ++dx) {
                    const int nx = x + dx;
                    const int ny = y + dy;
                    touches = nx >= x0 && ny >= y0 && nx < x0 + w && ny < y0 + h && canvas.Drawn(nx, ny);
                }
            }
            if (touches) {
                rim.emplace_back(x, y);
            }
        }
    }
    for (const auto& [x, y] : rim) {
        canvas.Ink(x, y, pal.shade);
    }
}

void DrawArt(Canvas& canvas, const Op& op)
{
    const std::string name = op.text; // named: the rows are the table's, not a temporary's
    const std::vector<std::string>& rows = ArtRows(name);
    if (rows.empty()) {
        return;
    }
    Colour tint = pal.amber;
    if (op.b != 0) {
        ArtColour(static_cast<char>(op.b), tint);
    }
    const int w = static_cast<int>(rows[0].size());
    const int h = static_cast<int>(rows.size());
    Art(canvas, op.text, op.x, op.y, tint);
    if (op.a != 1) {
        Outline(canvas, op.x - 1, op.y - 1, w + 2, h + 2);
    }
}

// The original's drawn pixels in the rectangle, kept as the shape and filled anew.
void DrawFill(Canvas& canvas, const Picture& original, const Op& op)
{
    std::vector<int> label;
    const std::vector<Component> components = Components(original, label);
    for (std::size_t id = 0; id < components.size(); ++id) {
        const Component& part = components[id];
        if (part.left < op.x || part.top < op.y || part.right >= op.x + op.w || part.bottom >= op.y + op.h) {
            continue; // each drawn part wholly inside the rectangle, filled in its own colour family
        }
        double r = 0;
        double g = 0;
        double b = 0;
        for (const std::size_t at : part.pixels) {
            r += original.pixels[at].r;
            g += original.pixels[at].g;
            b += original.pixels[at].b;
        }
        const auto n = static_cast<double>(part.pixels.size());
        Colour colour = Family({Byte(r / n), Byte(g / n), Byte(b / n)});
        if (op.b != 0) {
            ArtColour(static_cast<char>(op.b), colour);
        }
        const auto inside = [&](int x, int y) {
            return original.Drawn(x, y) && label[original.At(x, y)] == static_cast<int>(id);
        };
        const int pw = part.right - part.left + 1;
        const int ph = part.bottom - part.top + 1;
        for (const std::size_t at : part.pixels) {
            const int x = static_cast<int>(at % static_cast<std::size_t>(original.width));
            const int y = static_cast<int>(at / static_cast<std::size_t>(original.width));
            const bool top = !inside(x, y - 1) || !inside(x - 1, y);
            const bool bottom = !inside(x, y + 1) || !inside(x + 1, y);
            Colour c = colour;
            switch (op.a) {
            case 0: // a marker: a lit rim, a dark rim, diagonal hatching inside
                c = top ? Mix(colour, pal.textHot, 0.45)
                        : (bottom ? Times(colour, 0.4) : ((x + y) % 3 == 0 ? Times(colour, 0.6) : colour));
                break;
            case 1: { // a bar: lit along its top, darker toward its bottom
                const double t = ph > 1 ? static_cast<double>(y - part.top) / (ph - 1) : 0.0;
                c = !inside(x, y - 1) ? Mix(colour, pal.textHot, 0.5) : Times(colour, 1.0 - 0.45 * t);
                if (!inside(x, y + 1)) {
                    c = Times(colour, 0.35);
                }
                break;
            }
            case 2: // a gem: a light in its top left, dark below
                c = ((x - part.left) + (y - part.top) < (pw + ph) / 4) ? Mix(colour, pal.textHot, 0.6)
                                                                       : (bottom ? Times(colour, 0.45) : colour);
                break;
            default: // a dashed trace
                c = ((x + y) / 2) % 2 == 0 ? colour : Times(colour, 0.45);
                break;
            }
            canvas.Ink(x, y, c);
        }
    }
}

// ----- The emotes, drawn in their 50 x 50 cells.

void Disc(Canvas& canvas, double cx, double cy, double radius, Colour c)
{
    for (int y = static_cast<int>(cy - radius) - 1; y <= static_cast<int>(cy + radius) + 1; ++y) {
        for (int x = static_cast<int>(cx - radius) - 1; x <= static_cast<int>(cx + radius) + 1; ++x) {
            if (std::hypot(x + 0.5 - cx, y + 0.5 - cy) < radius) {
                canvas.Ink(x, y, c);
            }
        }
    }
}

void Ring(Canvas& canvas, double cx, double cy, double radius, Colour c)
{
    for (int y = static_cast<int>(cy - radius) - 1; y <= static_cast<int>(cy + radius) + 1; ++y) {
        for (int x = static_cast<int>(cx - radius) - 1; x <= static_cast<int>(cx + radius) + 1; ++x) {
            if (std::abs(std::hypot(x + 0.5 - cx, y + 0.5 - cy) - radius) < 0.75) {
                canvas.Ink(x, y, c);
            }
        }
    }
}

void Glyph(Canvas& canvas, char ch, int x0, int y0, int scale, Colour c)
{
    const std::vector<std::string>& g = Glyph5x7(ch);
    for (std::size_t r = 0; r < g.size(); ++r) {
        for (std::size_t k = 0; k < g[r].size(); ++k) {
            if (g[r][k] != '#') {
                continue;
            }
            for (int sy = 0; sy < scale; ++sy) {
                for (int sx = 0; sx < scale; ++sx) {
                    canvas.Ink(x0 + static_cast<int>(k) * scale + sx, y0 + static_cast<int>(r) * scale + sy, c);
                }
            }
        }
    }
}

// A cloud: overlapping puffs, lit on top.
void Cloud(Canvas& canvas, int cx, int cy, Colour body, Colour light)
{
    Disc(canvas, cx - 8, cy + 2, 6.5, body);
    Disc(canvas, cx + 8, cy + 2, 6.5, body);
    Disc(canvas, cx, cy - 2, 8.5, body);
    for (int x = cx - 14; x <= cx + 14; ++x) {
        for (int y = cy + 5; y <= cy + 8; ++y) {
            canvas.Ink(x, y, body);
        }
    }
    Disc(canvas, cx - 2, cy - 6, 3.0, light);
}

void Line(Canvas& canvas, int x0, int y0, int x1, int y1, Colour c)
{
    const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
    for (int s = 0; s <= steps; ++s) {
        const double t = steps == 0 ? 0.0 : static_cast<double>(s) / steps;
        canvas.Ink(static_cast<int>(std::lround(x0 + (x1 - x0) * t)), static_cast<int>(std::lround(y0 + (y1 - y0) * t)),
                   c);
    }
}

void DrawEmote(Canvas& canvas, const Op& op)
{
    const int x0 = op.x;
    const int y0 = op.y;
    const int f = op.b;
    Colour yellow;
    Colour white;
    Colour blue;
    Colour cyan;
    Colour steel;
    Colour dark;
    Colour red;
    Colour pink;
    Colour brown;
    ArtColour('y', yellow);
    ArtColour('W', white);
    ArtColour('b', blue);
    ArtColour('c', cyan);
    ArtColour('s', steel);
    ArtColour('S', dark);
    ArtColour('r', red);
    ArtColour('m', pink);
    ArtColour('n', brown);
    Erase(canvas, x0, y0, 50, 50);
    const int cx = x0 + 25;
    const int cy = y0 + 25;
    switch (op.a) {
    case 0: { // happy: a smiling sun, its rays turning
        for (int k = 0; k < 8; ++k) {
            const double angle = k * 0.785398 + f * 0.2;
            Line(canvas, cx + static_cast<int>(std::lround(13 * std::cos(angle))),
                 cy + static_cast<int>(std::lround(13 * std::sin(angle))),
                 cx + static_cast<int>(std::lround(18 * std::cos(angle))),
                 cy + static_cast<int>(std::lround(18 * std::sin(angle))), pal.orange);
        }
        Disc(canvas, cx, cy, 10.5, yellow);
        Disc(canvas, cx - 3, cy - 4, 3.0, white);
        canvas.Ink(cx - 4, cy - 2, pal.shade);
        canvas.Ink(cx + 3, cy - 2, pal.shade);
        canvas.Ink(cx - 4, cy - 3, pal.shade);
        canvas.Ink(cx + 3, cy - 3, pal.shade);
        for (int x = -5; x <= 5; ++x) {
            canvas.Ink(cx + x, cy + 3 + (std::abs(x) < 4 ? 1 : 0) + (std::abs(x) < 2 ? 1 : 0), pal.shade);
        }
        break;
    }
    case 1: // sad: a rain cloud, its drops falling
        Cloud(canvas, cx, cy - 6, steel, white);
        for (int k = 0; k < 4; ++k) {
            const int dx = -10 + k * 7;
            const int dy = (f * 4 + k * 5) % 14;
            for (int t = 0; t < 3; ++t) {
                canvas.Ink(cx + dx, cy + 6 + dy + t, blue);
            }
        }
        break;
    case 2:   // surprised: three alarm marks, one jumping
    case 3: { // confused: three question marks, one jumping
        const char mark = op.a == 2 ? '!' : '?';
        for (int k = 0; k < 3; ++k) {
            const int lift = (k == f % 3) ? 3 : 0;
            Glyph(canvas, mark, x0 + 6 + k * 13, y0 + 11 - lift, 2, op.a == 2 ? pal.alarm : cyan);
        }
        break;
    }
    case 4: { // sleepy: a thought bubble with a moon and a twinkle
        Disc(canvas, x0 + 9, y0 + 41, 2.0, white);
        Disc(canvas, x0 + 14, y0 + 35, 3.0, white);
        Disc(canvas, cx + 3, cy - 4, 15.0, white);
        Disc(canvas, cx + 3, cy - 4, 13.5, Colour{30, 40, 80});
        Disc(canvas, cx + 1, cy - 4, 8.0, yellow);
        Disc(canvas, cx + 5, cy - 6, 7.0, Colour{30, 40, 80});
        if (f % 2 == 0) {
            canvas.Ink(cx + 10, cy - 11, white);
            canvas.Ink(cx + 9, cy - 11, white);
            canvas.Ink(cx + 11, cy - 11, white);
            canvas.Ink(cx + 10, cy - 12, white);
            canvas.Ink(cx + 10, cy - 10, white);
        } else {
            canvas.Ink(cx + 12, cy + 2, white);
        }
        break;
    }
    case 5: { // angry: a red burst of swearing, shaking
        const int shake = (f % 2 == 0) ? -1 : 1;
        for (int y = -16; y <= 16; ++y) {
            for (int x = -20; x <= 20; ++x) {
                const double angle = std::atan2(y, x);
                const double edge = 14.0 + 3.0 * std::cos(angle * 9.0);
                if (std::hypot(x * 0.8, y) < edge) {
                    canvas.Ink(cx + x + shake, cy + y, pal.alarm);
                }
            }
        }
        const char* curse = "!#@%";
        for (int k = 0; k < 4; ++k) {
            Glyph(canvas, curse[k], cx - 13 + k * 7 + shake, cy - 3 + ((k + f) % 2), 1, k % 2 == 0 ? yellow : white);
        }
        break;
    }
    case 6: { // love: a heart beating down
        static const std::array<const char*, 4> kHearts{"heart13", "heart9", "heart7", "heart5"};
        const std::string heart = kHearts[static_cast<std::size_t>(f % 4)];
        const std::vector<std::string>& rows = ArtRows(heart);
        const int w = rows.empty() ? 0 : static_cast<int>(rows[0].size());
        const int h = static_cast<int>(rows.size());
        Art(canvas, kHearts[static_cast<std::size_t>(f % 4)], cx - w / 2, cy - h / 2, pal.alarm);
        Art(canvas, "heart5", cx + 10, cy - 14 - f, pal.alarm);
        Art(canvas, "heart5", cx - 15, cy - 10 - f, pal.alarm);
        break;
    }
    case 7: { // furious: a storm cloud with lightning
        Cloud(canvas, cx, cy - 6, dark, steel);
        if (f % 2 == 1) {
            const std::array<std::pair<int, int>, 5> bolt{std::pair{2, 4}, std::pair{-3, 11}, std::pair{2, 12},
                                                          std::pair{-2, 20}, std::pair{6, 10}};
            for (std::size_t k = 0; k + 1 < bolt.size(); ++k) {
                Line(canvas, cx + bolt[k].first, cy + bolt[k].second, cx + bolt[k + 1].first, cy + bolt[k + 1].second,
                     yellow);
                Line(canvas, cx + bolt[k].first + 1, cy + bolt[k].second, cx + bolt[k + 1].first + 1,
                     cy + bolt[k + 1].second, yellow);
            }
        }
        for (int k = 0; k < 3; ++k) {
            canvas.Ink(cx - 11 + k * 10, cy + 6 + (f * 3 + k * 4) % 10, blue);
            canvas.Ink(cx - 11 + k * 10, cy + 7 + (f * 3 + k * 4) % 10, blue);
        }
        break;
    }
    case 8: { // amazed: four sparkles closing in
        const int d = 17 - f * 4;
        for (const auto& [sx, sy] : {std::pair{-1, -1}, std::pair{1, -1}, std::pair{-1, 1}, std::pair{1, 1}}) {
            const int px = cx + sx * d;
            const int py = cy + sy * d;
            Line(canvas, px - 3, py, px + 3, py, yellow);
            Line(canvas, px, py - 3, px, py + 3, yellow);
            canvas.Ink(px, py, white);
        }
        if (f == 3) {
            Disc(canvas, cx, cy, 3.0, white);
        }
        break;
    }
    case 9: { // depressed: a noose, swaying
        const int sway = std::array<int, 4>{-2, 0, 2, 0}[static_cast<std::size_t>(f % 4)];
        Line(canvas, cx, y0 + 4, cx + sway, cy + 2, brown);
        Line(canvas, cx + 1, y0 + 4, cx + 1 + sway, cy + 2, brown);
        for (int y = 0; y < 4; ++y) {
            for (int x = -2; x <= 3; ++x) {
                canvas.Ink(cx + sway + x, cy + 2 + y, Colour{176, 110, 50}); // the knot
            }
        }
        for (int y = -8; y <= 8; ++y) {
            for (int x = -7; x <= 7; ++x) {
                const double d = std::hypot(x / 7.0, y / 8.0);
                if (d < 1.0 && d > 0.72) {
                    canvas.Ink(cx + sway + x, cy + 14 + y, brown);
                }
            }
        }
        break;
    }
    case 10: // drunk: bubbles rising
        for (int k = 0; k < 4; ++k) {
            const int y = y0 + 44 - ((f * 6 + k * 11) % 40);
            const int x = cx - 12 + k * 8 + (k % 2 == 0 ? 0 : 2);
            const double radius = 2.5 + (k % 3);
            Ring(canvas, x, y, radius, cyan);
            canvas.Ink(x - 1, y - 1, white);
        }
        break;
    case 11: { // trade: two people, goods passing between them
        Art(canvas, "person", x0 + 6, y0 + 21, pal.amber);
        Art(canvas, "personOrange", x0 + 39, y0 + 21, pal.amber);
        const int shift = f % 4;
        Art(canvas, "arrowRight", x0 + 14 + shift, y0 + 14, pal.amber);
        Art(canvas, "arrowLeft", x0 + 27 - shift, y0 + 35, pal.amber);
        break;
    }
    case 12: { // level up: the words rising, an arrow under them
        const int lift = f * 2;
        const char* top = "LEVEL";
        for (int k = 0; k < 5; ++k) {
            Glyph(canvas, top[k], x0 + 9 + k * 6, y0 + 14 - lift, 1, yellow);
        }
        Glyph(canvas, 'U', x0 + 18, y0 + 24 - lift, 1, pal.mint);
        Glyph(canvas, 'P', x0 + 24, y0 + 24 - lift, 1, pal.mint);
        for (int k = 0; k < 4; ++k) {
            Line(canvas, cx - k, y0 + 34 - lift + k, cx + k, y0 + 34 - lift + k, pal.mint);
        }
        break;
    }
    case 13: { // playful: a face with its tongue out, winking
        Disc(canvas, cx, cy, 11.5, yellow);
        Disc(canvas, cx - 4, cy - 5, 3.0, white);
        canvas.Ink(cx - 4, cy - 3, pal.shade);
        canvas.Ink(cx - 4, cy - 2, pal.shade);
        if (f % 2 == 0) {
            canvas.Ink(cx + 4, cy - 3, pal.shade);
            canvas.Ink(cx + 4, cy - 2, pal.shade);
        } else {
            Line(canvas, cx + 2, cy - 2, cx + 6, cy - 2, pal.shade);
        }
        Line(canvas, cx - 5, cy + 3, cx + 5, cy + 3, pal.shade);
        Disc(canvas, cx + 1, cy + 6, 3.0, pink);
        canvas.Ink(cx + 1, cy + 5, red);
        canvas.Ink(cx + 1, cy + 6, red);
        break;
    }
    default: // music: notes bobbing
        Art(canvas, "note", x0 + 9, y0 + 16 + ((f % 2 == 0) ? 0 : -3), pal.mint);
        Art(canvas, "note", x0 + 28, y0 + 10 + ((f % 2 == 0) ? -3 : 0), pal.mint);
        if (f >= 2) {
            Art(canvas, "note", x0 + 19, y0 + 28 - f, pal.mint);
        }
        break;
    }
    Outline(canvas, x0, y0, 50, 50);
}

// A scroll bar's part, the bitmap's own (the game blits it whole): a the part (0 up key, 1 down key, 2 thumb, 3 a
// level's slider knob, 4 track), b 1 pressed.
void DrawScrollPart(Canvas& canvas, const Op& op)
{
    switch (op.a) {
    case 0:
    case 1:
        DrawArrowKey(canvas, op.x, op.y, op.w, op.h, op.a == 0, op.b == 1, true);
        break;
    case 2:
        DrawTrack(canvas, op.x, op.y, op.w, op.h, true);
        DrawThumb(canvas, op.x + 1, op.y, op.w - 2, op.h, false);
        break;
    case 3:
        DrawThumb(canvas, op.x, op.y, op.w, op.h, true);
        break;
    default:
        DrawTrack(canvas, op.x, op.y, op.w, op.h, true);
        break;
    }
}

void DrawBadge(Canvas& canvas, const Op& op)
{
    Colour colour = pal.amber;
    ArtColour(static_cast<char>(op.b), colour);
    const bool filled = op.a == 3;
    for (int y = op.y; y < op.y + op.h; ++y) {
        for (int x = op.x; x < op.x + op.w; ++x) {
            const bool rim = x == op.x || y == op.y || x == op.x + op.w - 1 || y == op.y + op.h - 1;
            const bool corner = (x == op.x || x == op.x + op.w - 1) && (y == op.y || y == op.y + op.h - 1);
            if (corner) {
                continue; // the plate's corners clipped, as the original's
            }
            canvas.Ink(x, y, filled ? (rim ? Mix(colour, pal.textHot, 0.4) : colour) : (rim ? colour : pal.plate));
        }
    }
    const Colour ink = filled ? pal.ground : colour;
    const int cy = op.y + op.h / 2;
    const auto chevron = [&](int apexY) {
        for (int k = 0; k < 3; ++k) {
            canvas.Ink(op.x + 4 - k, apexY + k, ink);
            canvas.Ink(op.x + 4 + k, apexY + k, ink);
        }
    };
    if (op.a == 1) {
        chevron(cy - 1);
    } else {
        chevron(cy - 2);
        chevron(cy);
    }
    const std::string text = op.text;
    int x = op.x + 8;
    for (const char c : text) {
        const std::vector<std::string>& g = Glyph3x5(c);
        for (std::size_t r = 0; r < g.size(); ++r) {
            for (std::size_t k = 0; k < g[r].size(); ++k) {
                if (g[r][k] == '#') {
                    canvas.Ink(x + static_cast<int>(k), op.y + 1 + static_cast<int>(r),
                               filled ? pal.ground : pal.textHot);
                }
            }
        }
        x += 4;
    }
}

// A digit as a segment display: 1 px bars across, 2 px uprights, in the cell (left a pixel free each side, the top
// and bottom a pixel free), outlined in near-black.
void DrawDigits(Canvas& canvas, const Op& op)
{
    static const std::array<const char*, 10> kSegments{"abcdef", "bc",     "abged", "abgcd",   "fgbc",
                                                       "afgcd",  "afgedc", "abc",   "abcdefg", "abcdfg"};
    Colour colour = pal.amber;
    ArtColour(static_cast<char>(op.b), colour);
    if (pal.grey && Luma(colour) < 120.0) {
        // Mono greys by brightness: the dark reds would sink into a dark map, so they are lifted toward white
        colour = Mix(colour, pal.textHot, 0.6);
    }
    Erase(canvas, op.x, op.y, op.w, op.h);
    const std::string text = op.text;
    if (text.empty() || text[0] < '0' || text[0] > '9') {
        return;
    }
    const std::string on = kSegments[static_cast<std::size_t>(text[0] - '0')];
    const int x0 = op.x + 1;
    const int y0 = op.y + 1;
    const int w = op.w - 2;
    const int h = op.h - 2;
    const int mid = y0 + h / 2;
    const auto lit = [&](char s) { return on.find(s) != std::string::npos; };
    const Colour light = Mix(colour, pal.textHot, 0.35);
    for (int x = x0 + 1; x < x0 + w - 1; ++x) {
        if (lit('a')) {
            canvas.Ink(x, y0, light);
        }
        if (lit('g')) {
            canvas.Ink(x, mid, colour);
        }
        if (lit('d')) {
            canvas.Ink(x, y0 + h - 1, colour);
        }
    }
    for (int y = y0; y < y0 + h; ++y) {
        const bool upper = y <= mid;
        const bool lower = y >= mid;
        for (int t = 0; t < 2; ++t) {
            if ((upper && lit('f')) || (lower && lit('e'))) {
                canvas.Ink(x0 + t, y, upper ? light : colour);
            }
            if ((upper && lit('b')) || (lower && lit('c'))) {
                canvas.Ink(x0 + w - 1 - t, y, upper ? light : colour);
            }
        }
    }
    Outline(canvas, op.x, op.y, op.w, op.h);
}

void DrawSegments(Canvas& canvas, const Op& op)
{
    Colour colour = pal.amber;
    ArtColour(static_cast<char>(op.b), colour);
    const bool lit = op.a == 1 || op.a == 3;
    const Colour on = lit ? colour : Mix(pal.ground, colour, 0.16);
    const Colour top = lit ? Mix(colour, pal.textHot, 0.45) : on;
    for (int y = op.y; y < op.y + op.h; ++y) {
        for (int x = op.x; x < op.x + op.w; ++x) {
            if (op.a < 2 && (x - op.x) % 4 == 3) {
                continue; // the gaps between segments
            }
            canvas.Ink(x, y, y == op.y ? top : on);
        }
    }
}

} // namespace

Picture Draw(int library, std::uint32_t id, const Picture& original, Variant variant)
{
    Picture painted;
    if (kit::Paint(library, id, original, variant, painted)) {
        return painted;
    }
    return DrawBySpec(library, id, original, variant);
}

Picture DrawBySpec(int library, std::uint32_t id, const Picture& original, Variant variant)
{
    pal = PaletteOf(variant);
    drawing = variant;
    const BitmapSpec& spec = SpecOf(library, id);
    Canvas canvas(original);
    switch (spec.base) {
    case Base::kLayout:
        DrawLayout(canvas, original, spec.variant == 1);
        break;
    case Base::kScene:
        DrawScene(canvas, spec.variant);
        break;
    case Base::kHologram:
        DrawHologram(canvas, original);
        break;
    case Base::kEmblem:
        DrawEmblem(canvas);
        break;
    case Base::kPlain:
        DrawPlain(canvas);
        break;
    }
    for (const Op& op : spec.ops) {
        switch (op.kind) {
        case OpKind::kText:
            DrawText(canvas, op);
            break;
        case OpKind::kButton:
            DrawButton(canvas, op.x, op.y, op.w, op.h, op.a);
            break;
        case OpKind::kButtonGrid:
            DrawGrid(canvas, op, false);
            break;
        case OpKind::kIconGrid:
            DrawGrid(canvas, op, true);
            break;
        case OpKind::kIcon:
            DrawIcon(canvas, op);
            break;
        case OpKind::kStripes:
            DrawStripes(canvas, op, op.a == 1);
            break;
        case OpKind::kWell:
            DrawWell(canvas, op.x, op.y, op.w, op.h);
            break;
        case OpKind::kClear:
            for (int y = op.y; y < op.y + op.h; ++y) {
                for (int x = op.x; x < op.x + op.w; ++x) {
                    canvas.Put(x, y, op.a == 1 ? WellAt(x, y) : PlateAt(x, y), kOpMaterial);
                }
            }
            break;
        case OpKind::kLogo:
            DrawLogo(canvas, op);
            break;
        case OpKind::kErase:
            Erase(canvas, op.x, op.y, op.w, op.h);
            break;
        case OpKind::kArt:
            DrawArt(canvas, op);
            break;
        case OpKind::kFill:
            DrawFill(canvas, original, op);
            break;
        case OpKind::kEmote:
            DrawEmote(canvas, op);
            break;
        case OpKind::kScroll:
            DrawScroll(canvas, op);
            break;
        case OpKind::kScrollPart:
            DrawScrollPart(canvas, op);
            break;
        case OpKind::kBadge:
            DrawBadge(canvas, op);
            break;
        case OpKind::kDigits:
            DrawDigits(canvas, op);
            break;
        case OpKind::kSegments:
            DrawSegments(canvas, op);
            break;
        case OpKind::kGrid:
            DrawCells(canvas, op);
            break;
        case OpKind::kHeader:
            DrawHeader(canvas, op);
            break;
        }
    }
    if (pal.grey) {
        // Mono: every pixel we drew at its own brightness in grey (the game's transparent black stays where it is);
        // what is kept from the original (item art, swatches) is game content and keeps its colour.
        for (std::size_t at = 0; at < canvas.picture.pixels.size(); ++at) {
            const Colour was = original.pixels[at];
            const Colour now = canvas.picture.pixels[at];
            const bool kept = was.r == now.r && was.g == now.g && was.b == now.b;
            if (canvas.picture.opaque[at] != 0 && !kept) {
                const std::uint8_t v = std::max<std::uint8_t>(Byte(Luma(canvas.picture.pixels[at])), 8);
                canvas.picture.pixels[at] = Colour{v, v, v};
            }
        }
    }
    return canvas.picture;
}

} // namespace verity::tools::assets::synchro
