#include "Artwork.h"

#include "Face.h"
#include "Geometry.h"
#include "Number.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace verity::branding {

namespace {

// ---------------------------------------------------------------- the palette (brand.md, "Palette")

constexpr const char* kNavy950 = "#060A1C";   // tile edge, deepest night
constexpr const char* kNavy900 = "#0B1230";   // primary background
constexpr const char* kNavy700 = "#1A2858";   // tile glow
constexpr const char* kGold100 = "#FFE8A8";   // moon highlight
constexpr const char* kGold400 = "#F0BF4F";   // moon gold (flat / one-colour accent)
constexpr const char* kGold700 = "#C4861F";   // moon shadow
constexpr const char* kSilver = "#F2F5FF";    // verity silver (V highlight, light ink)
constexpr const char* kBlue300 = "#A9C1F4";   // verity blue (V shadow)
constexpr const char* kInk = "#14214F";       // ink navy for light backgrounds
constexpr const char* kInkBlue = "#2D4C9E";   // verity blue on light backgrounds
constexpr const char* kGoldDeepA = "#E0A238"; // moon on light backgrounds
constexpr const char* kGoldDeepB = "#A8690F";

// A colour scheme of the full-colour mark and the wordmark.
struct Scheme {
    std::array<const char*, 3> moon; // gradient stops; the light scheme has no third
    std::array<const char*, 2> v;
    const char* small; // the ENDLESS ONLINE line
    std::array<const char*, 2> word;
};

constexpr Scheme kDark{{kGold100, kGold400, kGold700}, {kSilver, kBlue300}, kGold400, {kSilver, "#C3D3F7"}};
constexpr Scheme kLight{{kGoldDeepA, kGoldDeepB, nullptr}, {kInkBlue, kInk}, kGoldDeepB, {kInk, kInk}};

// A tile's night: glow, middle, edge.
struct Tile {
    const char* glow;
    const char* mid;
    const char* edge;
};

constexpr Tile kNavyTile{kNavy700, kNavy900, kNavy950};

constexpr double kTrack = 16.0; // VERITY's letter spacing
constexpr double kSmall = 0.25; // the small line's cap height, of VERITY's

using Lines = std::vector<std::string>;

std::string Join(const Lines& lines)
{
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i != 0) {
            out += '\n';
        }
        out += lines[i];
    }
    return out;
}

void Append(Lines& to, const Lines& from)
{
    to.insert(to.end(), from.begin(), from.end());
}

std::string Attr(const char* name, double v)
{
    return std::string(name) + "=\"" + Num(v) + "\"";
}

// The document: <svg> with its viewBox, size and title, `defs` (when there are any) and `body`.
std::string Document(double w, double h, const std::string& title, const Lines& defs, const Lines& body)
{
    std::string out = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " + Num(w) + " " + Num(h) + "\" " +
                      Attr("width", w) + " " + Attr("height", h) + ">\n  <title>" + title + "</title>\n";
    if (!defs.empty()) {
        out += "  <defs>\n" + Join(defs) + "\n  </defs>\n";
    }
    return out + Join(body) + "\n</svg>\n";
}

// ---------------------------------------------------------------- the mark

// One colour for the moon and one for the V, in place of the gradients.
struct Ink {
    const char* moon;
    const char* v;
};

struct Part {
    Lines defs;
    Lines body;
};

// The gradients (for a full-colour scheme), the moon's path and the gap's mask. `p` is the ids' prefix.
Lines MarkDefs(const std::string& p, Box box, const MarkPaths& mark, const Scheme* scheme)
{
    Lines out;
    const auto [x0, y0, x1, y1] = box;
    if (scheme != nullptr) {
        const auto& g = scheme->moon;
        const std::string stops = g[2] != nullptr ? std::string("<stop offset=\"0\" stop-color=\"") + g[0] +
                                                        "\"/><stop offset=\".55\" stop-color=\"" + g[1] +
                                                        "\"/><stop offset=\"1\" stop-color=\"" + g[2] + "\"/>"
                                                  : std::string("<stop offset=\"0\" stop-color=\"") + g[0] +
                                                        "\"/><stop offset=\"1\" stop-color=\"" + g[1] + "\"/>";
        out.push_back("    <linearGradient id=\"" + p + "gold\" " + Attr("x1", x0) + " " + Attr("y1", y0) + " " +
                      Attr("x2", x1) + " " + Attr("y2", y1) + " gradientUnits=\"userSpaceOnUse\">" + stops +
                      "</linearGradient>");
        out.push_back("    <linearGradient id=\"" + p + "silver\" x1=\"0\" " + Attr("y1", y0) + " x2=\"0\" " +
                      Attr("y2", y1) + " gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" stop-color=\"" +
                      scheme->v[0] + "\"/><stop offset=\"1\" stop-color=\"" + scheme->v[1] + "\"/></linearGradient>");
    }
    out.push_back("    <path id=\"" + p + "moon\" d=\"" + mark.moon + "\"/>");
    const std::string area = Attr("x", x0 - 20) + " " + Attr("y", y0 - 20) + " " + Attr("width", x1 - x0 + 40) + " " +
                             Attr("height", y1 - y0 + 40);
    out.push_back("    <mask id=\"" + p + "gap\" maskUnits=\"userSpaceOnUse\" " + area + ">\n      <rect " + area +
                  " fill=\"#fff\"/>\n      <use href=\"#" + p + "moon\" fill=\"#000\" stroke=\"#000\" " +
                  Attr("stroke-width", 2 * mark.gap) + " stroke-linejoin=\"round\"/>\n    </mask>");
    return out;
}

// The mark centred on (cx, cy), the larger side of its box `size`: in the scheme's gradients, or in `ink`.
Part MarkGroup(double size, double cx, double cy, const std::string& p, const Scheme& scheme,
               std::optional<Ink> ink = std::nullopt, const Shape& v = GlyphV(), const MarkDesign& design = {})
{
    const MarkPaths mark = FitMark(size, cx, cy, design, v);
    const Box box{cx - size / 2, cy - size / 2, cx + size / 2, cy + size / 2};
    Part out{MarkDefs(p, box, mark, ink ? nullptr : &scheme), {}};
    const std::string vFill = ink ? ink->v : "url(#" + p + "silver)";
    const std::string moonFill = ink ? ink->moon : "url(#" + p + "gold)";
    out.body = {"  <path d=\"" + mark.v + "\" fill=\"" + vFill + "\" mask=\"url(#" + p + "gap)\"/>",
                "  <use href=\"#" + p + "moon\" fill=\"" + moonFill + "\"/>"};
    return out;
}

// A four-pointed star of radius r at (x, y).
std::string Sparkle(double x, double y, double r, const char* fill, double opacity = 1.0)
{
    const double k = r * 0.16;
    const auto p = [](double px, double py) { return Num(px) + " " + Num(py); };
    const std::string d = "M" + p(x, y - r) + "Q" + p(x + k, y - k) + " " + p(x + r, y) + "Q" + p(x + k, y + k) + " " +
                          p(x, y + r) + "Q" + p(x - k, y + k) + " " + p(x - r, y) + "Q" + p(x - k, y - k) + " " +
                          p(x, y - r) + "Z";
    const std::string o = opacity >= 1 ? "" : " opacity=\"" + Shortest(opacity) + "\"";
    return "  <path d=\"" + d + "\" fill=\"" + fill + "\"" + o + "/>";
}

// The tile's night sky, n square with corner radius rx, and its gold rim when it has rounded corners.
Part TileBackground(const std::string& p, double n, double rx, const Tile& tile)
{
    Part out;
    out.defs.push_back("    <radialGradient id=\"" + p + "sky\" " + Attr("cx", n * 0.42) + " " + Attr("cy", n * 0.34) +
                       " " + Attr("r", n * 0.78) +
                       " gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" stop-color=\"" + tile.glow +
                       "\"/><stop offset=\".6\" stop-color=\"" + tile.mid + "\"/><stop offset=\"1\" stop-color=\"" +
                       tile.edge + "\"/></radialGradient>");
    out.body.push_back("  <rect " + Attr("width", n) + " " + Attr("height", n) + " " + Attr("rx", rx) +
                       " fill=\"url(#" + p + "sky)\"/>");
    if (rx > 0) {
        const double sw = n / 256;
        out.body.push_back("  <rect " + Attr("x", sw / 2) + " " + Attr("y", sw / 2) + " " + Attr("width", n - sw) +
                           " " + Attr("height", n - sw) + " " + Attr("rx", rx - sw / 2) + " fill=\"none\" stroke=\"" +
                           kGold100 + "\" stroke-opacity=\".14\" " + Attr("stroke-width", sw) + "/>");
    }
    return out;
}

// The app tile: the night sky, two stars, the mark (`content` of the tile, centred on `at` of the 256 board) and a
// badge.
struct TileArt {
    double n = 256;
    double rx = 56;
    double content = 0.66;
    std::string title = "EO Verity";
    Tile tile = kNavyTile;
    Lines badge;
    Point at{128, 126};
};

std::string TileSvg(const TileArt& a)
{
    const double k = a.n / 256;
    const std::string p = "ev-";
    Part bg = TileBackground(p, a.n, a.rx * k, a.tile);
    const double cx = a.at.x * k;
    const double cy = a.at.y * k;
    const Part mark = MarkGroup(a.content * 256 * k, cx, cy, p, kDark);
    Lines body = bg.body;
    const double s = a.content / 0.66;
    body.push_back(Sparkle(cx + 70 * s * k, cy - 66 * s * k, 9 * s * k, kGold100, 0.95));
    body.push_back(Sparkle(cx + 88 * s * k, cy - 40 * s * k, 4.2 * s * k, kGold100, 0.7));
    Append(body, mark.body);
    Append(body, a.badge);
    Lines defs = bg.defs;
    Append(defs, mark.defs);
    return Document(a.n, a.n, a.title, defs, body);
}

// ---------------------------------------------------------------- the favicon (a simplified small mark)

// The favicon's V: wider and heavier, no serifs; and its moon: a thicker crescent, a wider gap.
const VShape kFaviconV{80.0, 27.0, 15.0, 6.0, 2.0, false};
const MarkDesign kFaviconMark{{124.0, 126.0}, 104.0, -62.0, 42.0, 98.0, 1.32, 76.0, 76.0, 9.0};

// The 32-grid favicon tile: a vertical gradient, the flat mark (gold moon, silver V) and a badge.
std::string FaviconSvg(const Tile& tile = kNavyTile, const std::string& title = "EO Verity", const Lines& badge = {})
{
    const int n = 32;
    const double rx = 7;
    const double content = 0.84;
    const std::string p = "fv-";
    const std::string size = std::to_string(n);
    Lines defs{"    <linearGradient id=\"" + p + "sky\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"" + size +
               "\" gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" stop-color=\"" + tile.glow +
               "\"/><stop offset=\"1\" stop-color=\"" + tile.edge + "\"/></linearGradient>"};
    Lines body{"  <rect width=\"" + size + "\" height=\"" + size + "\" " + Attr("rx", rx) + " fill=\"url(#" + p +
               "sky)\"/>"};
    const double half = n / 2.0;
    const Part mark = MarkGroup(content * n, half, half + 0.46 * n / 32, p, kDark, Ink{kGold400, kSilver},
                                GlyphV(kFaviconV), kFaviconMark);
    Append(defs, mark.defs);
    Append(body, mark.body);
    Append(body, badge);
    return Document(n, n, title, defs, body);
}

// ---------------------------------------------------------------- the wordmarks

struct Block {
    Lines defs;
    Lines body;
    double width = 0;
    double height = 0;
};

// The ENDLESS ONLINE line over VERITY, its top-left at (x, y), VERITY's cap height `cap`.
Block TextBlock(double x, double y, double cap, const std::string& p, const Scheme& scheme)
{
    const double sc = cap * kSmall;
    const double gapy = cap * 0.3;
    const double vy = y + (sc + gapy);
    const Word word = VerityPaths(kTrack, x, vy, cap / 100.0);
    Block out;
    out.defs.push_back("    <linearGradient id=\"" + p + "word\" x1=\"0\" " + Attr("y1", vy) + " x2=\"0\" " +
                       Attr("y2", vy + cap) + " gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" stop-color=\"" +
                       scheme.word[0] + "\"/><stop offset=\"1\" stop-color=\"" + scheme.word[1] +
                       "\"/></linearGradient>");
    // the small line spans VERITY's full width, inset by half a stroke so the ink's edges align
    const auto [small, sw] = MonoLine("ENDLESS ONLINE", word.width - 2.0 * cap / 100, sc, x + 1.0 * cap / 100, y, 2.5);
    out.body.push_back("  <path d=\"" + small + "\" fill=\"none\" stroke=\"" + scheme.small + "\" " +
                       Attr("stroke-width", sw) + " stroke-linejoin=\"round\" stroke-linecap=\"butt\"/>");
    out.body.push_back("  <g fill=\"url(#" + p + "word)\">");
    for (const std::string& d : word.letters) {
        out.body.push_back("    <path d=\"" + d + "\"/>");
    }
    out.body.push_back("  </g>");
    out.width = word.width;
    out.height = (vy - y) + cap * 1.02;
    return out;
}

struct Lockup {
    double width;
    double height;
    Lines defs;
    Lines body;
};

// The mark left of the text block. `pad` defaults to half the cap height.
Lockup Horizontal(const Scheme& scheme, double cap = 60.0, std::optional<double> padding = std::nullopt)
{
    const double mh = cap * 2.05; // the mark's height (its box), of VERITY's cap height
    const Box b = MarkBox();
    const double mw = mh * (b.x1 - b.x0) / (b.y1 - b.y0);
    const double size = std::max(mw, mh);
    const double gapx = cap * 0.62;
    const double sc = cap * kSmall;
    const double th = sc + cap * 0.3 + cap * 1.02;
    const double pad = padding.value_or(cap * 0.5);
    const double h = mh + 2 * pad;
    const double mx = pad + mw / 2;
    const double my = h / 2;
    const std::string p = "ev-";
    const Part mark = MarkGroup(size, mx, my, p, scheme);
    const double tx = pad + mw + gapx;
    const double ty = my - th / 2 + cap * 0.03;
    const Block text = TextBlock(tx, ty, cap, p, scheme);
    Lockup out{tx + text.width + pad, h, mark.defs, mark.body};
    Append(out.defs, text.defs);
    Append(out.body, text.body);
    return out;
}

// The mark over the text block.
Lockup Stacked(const Scheme& scheme, double cap = 60.0)
{
    const Box b = MarkBox();
    const double mh = cap * 2.6;
    const double mw = mh * (b.x1 - b.x0) / (b.y1 - b.y0);
    const double tw = VerityPaths(kTrack, 0, 0, cap / 100.0).width;
    const double pad = cap * 0.5;
    const double w = tw + 2 * pad;
    const std::string p = "ev-";
    const Part mark = MarkGroup(std::max(mw, mh), w / 2, pad + mh / 2, p, scheme);
    const double ty = pad + mh + cap * 0.5;
    const Block text = TextBlock(pad, ty, cap, p, scheme);
    Lockup out{w, ty + text.height + pad, mark.defs, mark.body};
    Append(out.defs, text.defs);
    Append(out.body, text.body);
    return out;
}

// The lockup's body inside a <g> moved to (x, y).
void PlaceLockup(Lines& body, const Lockup& lockup, double x, double y)
{
    body.push_back("  <g transform=\"translate(" + Num(x) + " " + Num(y) + ")\">");
    for (const std::string& line : lockup.body) {
        body.push_back("  " + line);
    }
    body.push_back("  </g>");
}

// ---------------------------------------------------------------- the banner and the stars

struct Star {
    double x, y, r, opacity; // x and y of the card's width and height
};

constexpr std::array<Star, 8> kStars{{{0.06, 0.22, 3.2, .55},
                                      {0.13, 0.74, 2.2, .4},
                                      {0.21, 0.36, 1.6, .35},
                                      {0.83, 0.24, 2.6, .5},
                                      {0.91, 0.66, 3.4, .55},
                                      {0.76, 0.8, 1.8, .35},
                                      {0.96, 0.18, 1.6, .3},
                                      {0.03, 0.55, 1.5, .3}}};

void Starfield(Lines& body, double w, double h, double scale)
{
    for (const Star& s : kStars) {
        body.push_back(Sparkle(w * s.x, h * s.y, s.r * scale, kGold100, s.opacity));
    }
}

// ---------------------------------------------------------------- the product icon family
// The mark stays; each tool changes the tile's night and adds an accent badge (bottom right). 32 px and up: the
// badge with its glyph. 16-24 px: a plain accent dot.

enum class Glyph : std::uint8_t { Server, Database, Globe, Image };

struct ToolIcon {
    const char* name;
    Tile tile;
    const char* accent;
    Glyph glyph;
};

constexpr std::array<ToolIcon, 4> kTools{{
    {"verity-server", {"#17544D", "#0A2F2D", "#041716"}, "#4FD8AE", Glyph::Server},
    {"verity-dbtool", {"#3B2C7A", "#1D1646", "#0D0A23"}, "#B79BFF", Glyph::Database},
    {"verity-worldtool", {"#5C3A14", "#2F1D0A", "#160D04"}, "#FFAA55", Glyph::Globe},
    {"verity-assets", {"#5E1B40", "#30102A", "#170713"}, "#FF86A8", Glyph::Image},
}};

// The badge's glyph on a +-26 unit board, in the tile's edge colour (`ink`) and the accent.
std::string GlyphSvg(Glyph glyph, const std::string& ink, const std::string& acc)
{
    switch (glyph) {
    case Glyph::Server:
        return "<rect x=\"-21\" y=\"-19\" width=\"42\" height=\"16\" rx=\"4\" fill=\"" + ink +
               "\"/><rect x=\"-21\" y=\"3\" width=\"42\" height=\"16\" rx=\"4\" fill=\"" + ink +
               "\"/><circle cx=\"12\" cy=\"-11\" r=\"3.4\" fill=\"" + acc +
               "\"/><circle cx=\"12\" cy=\"11\" r=\"3.4\" fill=\"" + acc + "\"/>";
    case Glyph::Database:
        return "<path d=\"M-19 -13A19 7 0 0 1 19 -13V13A19 7 0 0 1 -19 13Z\" fill=\"" + ink +
               "\"/><path d=\"M-19 -13A19 7 0 0 0 19 -13M-19 0A19 7 0 0 0 19 0\" fill=\"none\" stroke=\"" + acc +
               "\" stroke-width=\"3.4\"/>";
    case Glyph::Globe:
        return "<circle r=\"18.5\" fill=\"none\" stroke=\"" + ink +
               "\" stroke-width=\"5.5\"/><path d=\"M0 -18.5C-11 -9 -11 9 0 18.5C11 9 11 -9 0 -18.5ZM-18.5 0H18.5\" "
               "fill=\"none\" stroke=\"" +
               ink + "\" stroke-width=\"4.2\"/>";
    case Glyph::Image:
        break;
    }
    return "<rect x=\"-20\" y=\"-16\" width=\"40\" height=\"32\" rx=\"5\" fill=\"" + ink +
           "\"/><path d=\"M-15 11L-4 -2L3 6L8 1L15 11Z\" fill=\"" + acc +
           "\"/><circle cx=\"8\" cy=\"-7\" r=\"3.6\" fill=\"" + acc + "\"/>";
}

// A badge: the accent disc of radius r at (c, c), ringed in the tile's edge colour, with the glyph scaled by `scale`
// (none for a plain dot).
Lines Badge(const ToolIcon& tool, double c, double r, double ring, std::optional<double> scale)
{
    Lines body{"  <circle " + Attr("cx", c) + " " + Attr("cy", c) + " " + Attr("r", r + ring) + " fill=\"" +
                   tool.tile.edge + "\"/>",
               "  <circle " + Attr("cx", c) + " " + Attr("cy", c) + " " + Attr("r", r) + " fill=\"" + tool.accent +
                   "\"/>"};
    if (scale) {
        body.push_back("  <g transform=\"translate(" + Num(c) + " " + Num(c) + ") scale(" + Shortest(*scale) + ")\">" +
                       GlyphSvg(tool.glyph, tool.tile.edge, tool.accent) + "</g>");
    }
    return body;
}

// The 256-board badge: centre 200, radius 44, ring 9.
Lines LargeBadge(const ToolIcon& tool, double n)
{
    const double k = n / 256;
    const double r = 44 * k;
    return Badge(tool, 200 * k, r, 9 * k, RoundTo(r / 34, 3));
}

// The 32-grid badge: centre 24.6, radius 6.6 with its glyph or 5.6 as a dot, ring 1.4.
Lines SmallBadge(const ToolIcon& tool, double n, bool glyph)
{
    const double k = n / 32;
    const double r = (glyph ? 6.6 : 5.6) * k;
    return Badge(tool, 24.6 * k, r, 1.4 * k, glyph ? std::optional(RoundTo(r / 31, 3)) : std::nullopt);
}

// ---------------------------------------------------------------- the Play / Host strip
// A band under the wordmark (the README banner, the social preview, the release header) saying where the game runs:
// two pitches side by side, each an icon-family badge and its label over two lines, set in Inter as paths (Face.h).

struct Pitch {
    Glyph glyph;
    const char* accent; // the badge: the program's accent and its tile's edge (brand.md, "Product icon family")
    const char* ink;
    std::string_view label;
    std::array<std::string_view, 2> lines;
};

// Play: the client's gold, a globe (the browser). Host: verity-server's jade and its server rack.
const std::array<Pitch, 2> kPitches{{
    {Glyph::Globe, kGold400, kNavy950, "PLAY", {"In your browser on any device,", "or download for Windows or Linux"}},
    {Glyph::Server,
     kTools[0].accent,
     kTools[0].tile.edge,
     "HOST A SERVER",
     {"Windows \xC2\xB7 macOS \xC2\xB7 Linux", "Docker \xC2\xB7 LXC"}},
}};

// The strip's measures at scale 1 (the README banner): the badge's radius and the gap after it; the label's cap
// height (Inter SemiBold, tracked by a fraction of it) and the lines' (Inter Medium); the gap from the label's
// baseline to the first line's cap line, and the lines' baseline-to-baseline step.
constexpr double kStripHeight = 128.0;
constexpr double kBadgeRadius = 25.0;
constexpr double kBadgeGap = 20.0;
constexpr double kLabelCap = 11.5;
constexpr double kLabelTracking = 0.16;
constexpr double kLineCap = 17.0;
constexpr double kLabelToLine = 13.0;
constexpr double kLineStep = 30.0;

// A line of set text with its cap line at (x, y), filled with `colour`.
std::string TextPath(const SetLine& text, double x, double y, const char* colour)
{
    return "  <path transform=\"translate(" + Num(x) + " " + Num(y) + ")\" d=\"" + text.d + "\" fill=\"" + colour +
           "\"/>";
}

// The strip across (x, y), `w` wide and kStripHeight x `k` high. `p` is the ids' prefix.
Part Strip(const std::string& p, double x, double y, double w, double k)
{
    const double h = kStripHeight * k;
    Part out;
    out.defs.push_back("    <linearGradient id=\"" + p + "rule\" " + Attr("x1", x) + " y1=\"0\" " + Attr("x2", x + w) +
                       " y2=\"0\" gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" stop-color=\"" + kGold400 +
                       "\" stop-opacity=\"0\"/><stop offset=\".5\" stop-color=\"" + kGold400 +
                       "\" stop-opacity=\".6\"/><stop offset=\"1\" stop-color=\"" + kGold400 +
                       "\" stop-opacity=\"0\"/></linearGradient>");
    // the band: the night deepened, a gold hairline fading out at both ends along its top, and a divider
    out.body.push_back("  <rect " + Attr("x", x) + " " + Attr("y", y) + " " + Attr("width", w) + " " +
                       Attr("height", h) + " fill=\"" + kNavy950 + "\" fill-opacity=\".55\"/>");
    out.body.push_back("  <path d=\"M" + Num(x) + " " + Num(y) + "H" + Num(x + w) + "\" stroke=\"url(#" + p +
                       "rule)\" " + Attr("stroke-width", 1.5 * k) + "/>");
    const double mid = x + w / 2;
    out.body.push_back("  <path d=\"M" + Num(mid) + " " + Num(y + h * 0.24) + "V" + Num(y + h * 0.76) + "\" stroke=\"" +
                       kGold100 + "\" stroke-opacity=\".18\" " + Attr("stroke-width", 1.5 * k) + "/>");
    const double r = kBadgeRadius * k;
    const double labelCap = kLabelCap * k;
    const double lineCap = kLineCap * k;
    const double block = labelCap + kLabelToLine * k + lineCap + kLineStep * k;
    const double top = y + (h - block) / 2;
    const double cy = y + h / 2;
    for (std::size_t i = 0; i < kPitches.size(); ++i) {
        const Pitch& pitch = kPitches[i];
        const SetLine label = Typeset(InterSemiBold(), pitch.label, labelCap, kLabelTracking);
        const SetLine first = Typeset(InterMedium(), pitch.lines[0], lineCap);
        const SetLine second = Typeset(InterMedium(), pitch.lines[1], lineCap);
        const double textWidth = std::max({label.width, first.width, second.width});
        const double cx = x + w * (2.0 * static_cast<double>(i) + 1) / 4;
        const double left = cx - (2 * r + kBadgeGap * k + textWidth) / 2;
        // the badge: the accent disc and its glyph (as the icon family's), in a faint ring of the accent
        const double bx = left + r;
        out.body.push_back("  <circle " + Attr("cx", bx) + " " + Attr("cy", cy) + " " + Attr("r", r + 6 * k) +
                           " fill=\"none\" stroke=\"" + pitch.accent + "\" stroke-opacity=\".28\" " +
                           Attr("stroke-width", 1.5 * k) + "/>");
        out.body.push_back("  <circle " + Attr("cx", bx) + " " + Attr("cy", cy) + " " + Attr("r", r) + " fill=\"" +
                           pitch.accent + "\"/>");
        out.body.push_back("  <g transform=\"translate(" + Num(bx) + " " + Num(cy) + ") scale(" +
                           Shortest(RoundTo(r / 34, 3)) + ")\">" + GlyphSvg(pitch.glyph, pitch.ink, pitch.accent) +
                           "</g>");
        const double tx = bx + r + kBadgeGap * k;
        const double ly = top + labelCap + kLabelToLine * k;
        out.body.push_back(TextPath(label, tx, top, kGold400));
        out.body.push_back(TextPath(first, tx, ly, kSilver));
        out.body.push_back(TextPath(second, tx, ly + kLineStep * k, kSilver));
    }
    return out;
}

// The README banner: the night card with its stars and the horizontal wordmark, and the strip along its foot.
std::string Banner()
{
    const int w = 1200;
    const double top = 284;
    const double h = top + kStripHeight;
    const Lockup lockup = Horizontal(kDark, 78, 0.0);
    const double ox = (w - lockup.width) / 2;
    const double oy = (top - lockup.height) / 2 + 4;
    const std::string p = "bn-";
    Lines defs{"    <radialGradient id=\"" + p + "sky\" cx=\"" + Shortest(w / 2.0) + "\" cy=\"" + Shortest(top * 0.2) +
                   "\" r=\"" + Shortest(w * 0.62) +
                   "\" gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" stop-color=\"" + kNavy700 +
                   "\"/><stop offset=\".55\" stop-color=\"" + kNavy900 + "\"/><stop offset=\"1\" stop-color=\"" +
                   kNavy950 + "\"/></radialGradient>",
               "    <clipPath id=\"" + p + "card\"><rect width=\"" + std::to_string(w) + "\" " + Attr("height", h) +
                   " rx=\"20\"/></clipPath>"};
    Append(defs, lockup.defs);
    const Part strip = Strip(p, 0, top, w, 1.0);
    Append(defs, strip.defs);
    Lines body{"  <rect width=\"" + std::to_string(w) + "\" " + Attr("height", h) + " rx=\"20\" fill=\"url(#" + p +
               "sky)\"/>"};
    Starfield(body, w, top, 1.0);
    PlaceLockup(body, lockup, ox, oy);
    body.push_back("  <g clip-path=\"url(#" + p + "card)\">");
    Append(body, strip.body);
    body.push_back("  </g>");
    body.push_back("  <rect x=\".75\" y=\".75\" width=\"" + Shortest(w - 1.5) + "\" " + Attr("height", h - 1.5) +
                   " rx=\"19.25\" fill=\"none\" stroke=\"" + kGold100 +
                   "\" stroke-opacity=\".16\" stroke-width=\"1.5\"/>");
    return Document(w, h, "EO Verity", defs, body);
}

// The strip alone on a transparent ground, 1280 wide at scale 1.125: the social preview's foot (tools/social.html).
std::string StripSvg()
{
    const int w = 1280;
    const double k = 1.125;
    const Part strip = Strip("ps-", 0, 0, w, k);
    return Document(w, kStripHeight * k, "EO Verity: play and host", strip.defs, strip.body);
}

} // namespace

std::vector<GeneratedFile> Artwork()
{
    std::vector<GeneratedFile> out;
    const auto add = [&](std::string path, std::string text) { out.push_back({std::move(path), std::move(text)}); };

    // the marks
    const auto mark = [](const std::string& title, const Scheme& scheme, std::optional<Ink> ink) {
        const Part m = MarkGroup(224, 128, 128, "ev-", scheme, ink);
        return Document(256, 256, title, m.defs, m.body);
    };
    add("mark.svg", mark("EO Verity", kDark, std::nullopt));
    add("mark-light.svg", mark("EO Verity", kLight, std::nullopt));
    add("mark-mono-light.svg", mark("EO Verity (one colour, light ink)", kDark, Ink{kSilver, kSilver}));
    add("mark-mono-dark.svg", mark("EO Verity (one colour, dark ink)", kDark, Ink{kNavy900, kNavy900}));
    add("mark-on-navy.svg", TileSvg({}));
    TileArt touch;
    touch.rx = 0;
    touch.content = 0.62;
    add("apple-touch-icon.svg", TileSvg(touch));
    TileArt maskable;
    maskable.rx = 0;
    maskable.content = 0.54;
    add("icon-maskable.svg", TileSvg(maskable));

    add("favicon.svg", FaviconSvg());

    // the wordmarks
    for (const auto& [scheme, tag] : {std::pair{&kDark, "on-dark"}, std::pair{&kLight, "on-light"}}) {
        const Lockup h = Horizontal(*scheme);
        add(std::string("wordmark-horizontal-") + tag + ".svg",
            Document(h.width, h.height, "EO Verity", h.defs, h.body));
        const Lockup s = Stacked(*scheme);
        add(std::string("wordmark-stacked-") + tag + ".svg", Document(s.width, s.height, "EO Verity", s.defs, s.body));
    }

    add("readme-banner.svg", Banner());
    add("play-host-strip.svg", StripSvg());

    // the product icons
    for (const ToolIcon& tool : kTools) {
        const std::string name = tool.name;
        const std::string title = "EO Verity " + name.substr(name.find('-') + 1);
        TileArt art;
        art.content = 0.62;
        art.at = {118, 118};
        art.title = title;
        art.tile = tool.tile;
        art.badge = LargeBadge(tool, 256);
        std::string folder = "icons/";
        folder.append(name).append("/").append(name);
        add(folder + ".svg", TileSvg(art));
        add(folder + "-32.svg", FaviconSvg(tool.tile, title, SmallBadge(tool, 32, true)));
        add(folder + "-16.svg", FaviconSvg(tool.tile, title, SmallBadge(tool, 32, false)));
    }
    return out;
}

// ---------------------------------------------------------------- the release header

namespace {

// Monoline figures and capitals on the ENDLESS ONLINE grid (cap height 18), centre-line strokes: path, advance.
struct Figure {
    char c;
    std::string_view d;
    double width;
};

constexpr std::array<Figure, 17> kFigures{{
    {'0', "M6 0C9.6 0 12 3.6 12 9S9.6 18 6 18S0 14.4 0 9S2.4 0 6 0Z", 12},
    {'1', "M1.4 3.6L6.2 0V18", 6.2},
    {'2', "M.8 4.6C1 1.8 3.2 0 6 0C9 0 11.2 2 11.2 5C11.2 7.6 9.6 9.3 7.4 11.2L.6 18H11.8", 11.8},
    {'3', "M1 0H11L5.4 7.2C9 7.2 11.6 9.4 11.6 12.6C11.6 15.9 9.1 18 5.9 18C3.4 18 1.4 16.8 .4 14.8", 11.6},
    {'4', "M8.8 18V0L0 12.6H12", 12},
    {'5',
     "M10.8 0H2.2L1.2 8.2C2.4 7.4 3.9 7 5.6 7C9 7 11.6 9.3 11.6 12.5C11.6 15.8 9 18 5.8 18C3.4 18 1.4 16.9 .4 14.9",
     11.6},
    {'6',
     "M9.8 1.2C8.6 .4 7.3 0 6 0C2.6 0 .4 3.6 .4 9.6C.4 15 2.6 18 6 18C9.2 18 11.6 15.6 11.6 12.2C11.6 9 9.4 6.8 6.2 "
     "6.8C3.6 6.8 1.4 8.2 .6 10.6",
     11.6},
    {'7', "M0 0H11.6L4 18", 11.6},
    {'8',
     "M6 8.2C3.4 8.2 1.4 6.4 1.4 4.1S3.4 0 6 0S10.6 1.8 10.6 4.1S8.6 8.2 6 8.2ZM6 8.2C9.2 8.2 11.6 10.2 11.6 13.1S9.2 "
     "18 6 18S.4 16 .4 13.1S2.8 8.2 6 8.2Z",
     12},
    {'9',
     "M2.2 16.8C3.4 17.6 4.7 18 6 18C9.4 18 11.6 14.4 11.6 8.4C11.6 3 9.4 0 6 0C2.8 0 .4 2.4 .4 5.8C.4 9 2.6 11.2 5.8 "
     "11.2C8.4 11.2 10.6 9.8 11.4 7.4",
     11.6},
    {'.', "M1.6 16.9H1.6", 3.2},
    {'-', "M0 10.5H7", 7},
    {'R', "M0 18V0H6.2C9.2 0 11.2 1.9 11.2 4.8S9.2 9.6 6.2 9.6H0M6.2 9.6L11.6 18", 11.6},
    {'E', "M10 0H0V18H10M0 9H8.6", 10},
    {'L', "M0 0V18H9.6", 9.6},
    {'A', "M0 18L7 0L14 18M2.6 11.6H11.4", 14},
    {'S',
     "M10.6 3.2C9.6 1.2 7.8 0 5.4 0C2.6 0 .7 1.7 .7 4.5C.7 7.4 3 8.3 5.7 9C8.6 9.7 11 10.8 11 13.6C11 16.4 8.8 18 "
     "5.6 18C3 18 1 16.8 0 14.6",
     11},
}};

const Figure* FindFigure(char c)
{
    const auto it = std::find_if(kFigures.begin(), kFigures.end(), [c](const Figure& f) { return f.c == c; });
    return it == kFigures.end() ? nullptr : &*it;
}

// `text` as one path at cap height `cap`, the letters `track` apart (on the cap-18 grid); and its width.
std::pair<std::string, double> FigureRun(std::string_view text, double cap, double track)
{
    const double k = cap / 18.0;
    double x = 0.0;
    std::string d;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const Figure* f = FindFigure(text[i]);
        d += TransformPath(f->d, k, x * k, 0);
        x += f->width + (i + 1 < text.size() ? track : 0);
    }
    return {d, x * k};
}

std::string Header(std::string_view version)
{
    const int w = 1600;
    const int h = 900;
    const std::string p = "rh-";
    Lines defs{"    <radialGradient id=\"" + p +
               "sky\" cx=\"800\" cy=\"250\" r=\"1000\" gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" "
               "stop-color=\"" +
               kNavy700 + "\"/><stop offset=\".5\" stop-color=\"" + kNavy900 + "\"/><stop offset=\"1\" stop-color=\"" +
               kNavy950 + "\"/></radialGradient>"};
    Lines body{"  <rect width=\"" + std::to_string(w) + "\" height=\"" + std::to_string(h) + "\" fill=\"url(#" + p +
               "sky)\"/>"};
    const double k = 1.35; // the Play / Host strip's scale; the stars stay above it
    Starfield(body, w, h - kStripHeight * k, 1.6);
    const Lockup lockup = Horizontal(kDark, 96, 0.0);
    const double ox = (w - lockup.width) / 2;
    const double oy = 136;
    Append(defs, lockup.defs);
    PlaceLockup(body, lockup, ox, oy);
    // the rule and the label
    const double mid = w / 2.0;
    const double ry = oy + lockup.height + 92;
    body.push_back("  <path d=\"M" + Num(mid - 260) + " " + Num(ry) + "H" + Num(mid - 70) + "M" + Num(mid + 70) + " " +
                   Num(ry) + "H" + Num(mid + 260) + "\" stroke=\"" + kGold400 +
                   "\" stroke-opacity=\".55\" stroke-width=\"1.5\"/>");
    body.push_back(Sparkle(mid, ry, 9, kGold100));
    const auto [label, labelWidth] = FigureRun("RELEASE", 16, 9);
    body.push_back("  <path transform=\"translate(" + Num(mid - labelWidth / 2) + " " + Num(ry + 34) + ")\" d=\"" +
                   label + "\" fill=\"none\" stroke=\"" + kGold400 + "\" " + Attr("stroke-width", 2.4 * 16 / 18) +
                   " stroke-linejoin=\"round\"/>");
    // the version slot
    const auto [figures, figuresWidth] = FigureRun(version, 120, 6.5);
    const double vy = ry + 96;
    body.push_back("  <!-- version slot: regenerate with  verity-branding release-header X.Y.Z -->");
    body.push_back("  <g id=\"" + p + "version\" transform=\"translate(" + Num(mid - figuresWidth / 2) + " " + Num(vy) +
                   ")\">");
    body.push_back("    <path d=\"" + figures + "\" fill=\"none\" stroke=\"url(#" + p + "silver-v)\" " +
                   Attr("stroke-width", 2.0 * 120 / 18) + " stroke-linejoin=\"round\" stroke-linecap=\"round\"/>");
    body.push_back("  </g>");
    defs.push_back(
        "    <linearGradient id=\"" + p +
        "silver-v\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"120\" gradientUnits=\"userSpaceOnUse\"><stop offset=\"0\" "
        "stop-color=\"" +
        kSilver + "\"/><stop offset=\"1\" stop-color=\"" + kBlue300 + "\"/></linearGradient>");
    // the Play / Host strip along the foot
    const Part strip = Strip(p, 0, h - kStripHeight * k, w, k);
    Append(defs, strip.defs);
    Append(body, strip.body);
    return Document(w, h, "EO Verity " + std::string(version), defs, body);
}

} // namespace

std::vector<std::string_view> StripTexts()
{
    std::vector<std::string_view> out;
    for (const Pitch& pitch : kPitches) {
        out.push_back(pitch.label);
        out.insert(out.end(), pitch.lines.begin(), pitch.lines.end());
    }
    return out;
}

bool DrawableVersion(std::string_view version)
{
    return std::all_of(version.begin(), version.end(), [](char c) { return FindFigure(c) != nullptr; });
}

GeneratedFile ReleaseHeader(std::string_view version)
{
    if (!DrawableVersion(version)) {
        throw std::runtime_error("version may use only 0-9 . - and the letters of RELEASE");
    }
    return {"release/release-header-" + std::string(version) + ".svg", Header(version)};
}

GeneratedFile ReleaseHeaderTemplate()
{
    return {"release/release-header-template.svg", Header("1.3.0")};
}

} // namespace verity::branding
