#include "Geometry.h"

#include "Number.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <functional>
#include <numbers>
#include <stdexcept>

namespace verity::branding {

namespace {

std::string Pt(Point p)
{
    return Num(p.x) + " " + Num(p.y);
}

} // namespace

// ---------------------------------------------------------------- contours

Contour& Contour::L(std::initializer_list<Point> ps)
{
    for (const Point p : ps) {
        segments_.push_back({Segment::Kind::Line, {}, {}, p});
    }
    return *this;
}

Contour& Contour::Q(Point c, Point p)
{
    segments_.push_back({Segment::Kind::Quad, c, {}, p});
    return *this;
}

Contour& Contour::C(Point c1, Point c2, Point p)
{
    segments_.push_back({Segment::Kind::Cubic, c1, c2, p});
    return *this;
}

std::vector<Point> Contour::points() const
{
    std::vector<Point> out{start_};
    for (const Segment& s : segments_) {
        if (s.kind != Segment::Kind::Line) {
            out.push_back(s.c1);
        }
        if (s.kind == Segment::Kind::Cubic) {
            out.push_back(s.c2);
        }
        out.push_back(s.to);
    }
    return out;
}

double Contour::area() const
{
    const std::vector<Point> ps = points();
    double a = 0.0;
    for (std::size_t i = 0; i < ps.size(); ++i) {
        const Point p = ps[i];
        const Point q = ps[(i + 1) % ps.size()];
        a += p.x * q.y - q.x * p.y;
    }
    return a / 2;
}

Contour Contour::reversed() const
{
    // the segments' end points: node i is where segment i starts
    std::vector<Point> nodes{start_};
    for (const Segment& s : segments_) {
        nodes.push_back(s.to);
    }
    Contour r(nodes.back());
    for (std::size_t i = segments_.size(); i-- > 0;) {
        const Segment& s = segments_[i];
        switch (s.kind) {
        case Segment::Kind::Line:
            r.L({nodes[i]});
            break;
        case Segment::Kind::Quad:
            r.Q(s.c1, nodes[i]);
            break;
        case Segment::Kind::Cubic:
            r.C(s.c2, s.c1, nodes[i]);
            break;
        }
    }
    return r;
}

Contour Contour::oriented(bool clockwise) const
{
    return (area() > 0) == clockwise ? *this : reversed();
}

Contour Contour::shifted(double dx, double dy) const
{
    const auto t = [&](Point p) { return Point{p.x + dx, p.y + dy}; };
    Contour n(t(start_));
    for (Segment s : segments_) {
        s.c1 = s.kind == Segment::Kind::Line ? s.c1 : t(s.c1);
        s.c2 = s.kind == Segment::Kind::Cubic ? t(s.c2) : s.c2;
        s.to = t(s.to);
        n.segments_.push_back(s);
    }
    return n;
}

std::string Contour::d(double dx, double dy, double k) const
{
    const auto t = [&](Point p) { return Point{p.x * k + dx, p.y * k + dy}; };
    std::string out = "M" + Pt(t(start_));
    Point cur = start_;
    for (const Segment& s : segments_) {
        switch (s.kind) {
        case Segment::Kind::Line:
            if (std::fabs(s.to.y - cur.y) < 1e-9) {
                out += "H" + Num(t(s.to).x);
            } else if (std::fabs(s.to.x - cur.x) < 1e-9) {
                out += "V" + Num(t(s.to).y);
            } else {
                out += "L" + Pt(t(s.to));
            }
            break;
        case Segment::Kind::Quad:
            out += "Q" + Pt(t(s.c1)) + " " + Pt(t(s.to));
            break;
        case Segment::Kind::Cubic:
            out += "C" + Pt(t(s.c1)) + " " + Pt(t(s.c2)) + " " + Pt(t(s.to));
            break;
        }
        cur = s.to;
    }
    return out + "Z";
}

std::string PathData(const Shape& contours, double dx, double dy, double k)
{
    std::string out;
    for (const Contour& c : contours) {
        out += c.d(dx, dy, k);
    }
    return out;
}

Box BoundingBox(const Shape& contours)
{
    bool first = true;
    Box b;
    for (const Contour& c : contours) {
        for (const Point p : c.points()) {
            if (first) {
                b = {p.x, p.y, p.x, p.y};
                first = false;
            }
            b.x0 = std::min(b.x0, p.x);
            b.y0 = std::min(b.y0, p.y);
            b.x1 = std::max(b.x1, p.x);
            b.y1 = std::max(b.y1, p.y);
        }
    }
    return b;
}

// ---------------------------------------------------------------- the letter kit

namespace {

using EdgeX = std::function<double(double)>;

// x as a function of y along the line p-q.
EdgeX LineX(Point p, Point q)
{
    return [p, q](double y) { return p.x + (q.x - p.x) * (y - p.y) / (q.y - p.y); };
}

Point Intersect(Point p1, Point p2, Point p3, Point p4)
{
    const double den = (p1.x - p2.x) * (p3.y - p4.y) - (p1.y - p2.y) * (p3.x - p4.x);
    const double a = p1.x * p2.y - p1.y * p2.x;
    const double b = p3.x * p4.y - p3.y * p4.x;
    return {(a * (p3.x - p4.x) - (p1.x - p2.x) * b) / den, (a * (p3.y - p4.y) - (p1.y - p2.y) * b) / den};
}

Contour Polygon(std::initializer_list<Point> ps)
{
    Contour c(*ps.begin());
    for (auto it = ps.begin() + 1; it != ps.end(); ++it) {
        c.L({*it});
    }
    return c;
}

// The letters' weights: stem 15, hairline 6.4; a serif is 3.6 high, 7 out, on a bracket of 7.
constexpr double kStem = 15.0;
constexpr double kThin = 6.4;
constexpr double kSerifH = 3.6;
constexpr double kBracket = 7.0;
constexpr double kSerifOut = 7.0;

// Which corners of a stem carry a serif: top left, top right, bottom left, bottom right.
struct Serifs {
    bool topLeft = true;
    bool topRight = true;
    bool bottomLeft = true;
    bool bottomRight = true;
};

// A vertical stem from x0, y0 to y1, with a bracketed serif at each corner `serifs` names.
Contour Stem(double x0, double y0, double y1, Serifs serifs)
{
    const double x1 = x0 + kStem;
    const double sh = kSerifH;
    const double b = kBracket;
    const double tl = serifs.topLeft ? kSerifOut : 0.0;
    const double tr = serifs.topRight ? kSerifOut : 0.0;
    const double bl = serifs.bottomLeft ? kSerifOut : 0.0;
    const double br = serifs.bottomRight ? kSerifOut : 0.0;
    Contour c({x0 - tl, y0});
    c.L({{x1 + tr, y0}});
    if (serifs.topRight) {
        c.L({{x1 + tr, y0 + sh}}).Q({x1, y0 + sh}, {x1, y0 + sh + b});
    }
    if (serifs.bottomRight) {
        c.L({{x1, y1 - sh - b}}).Q({x1, y1 - sh}, {x1 + br, y1 - sh}).L({{x1 + br, y1}});
    } else {
        c.L({{x1, y1}});
    }
    c.L({{x0 - bl, y1}});
    if (serifs.bottomLeft) {
        c.L({{x0 - bl, y1 - sh}}).Q({x0, y1 - sh}, {x0, y1 - sh - b});
    }
    if (serifs.topLeft) {
        c.L({{x0, y0 + sh + b}}).Q({x0, y0 + sh}, {x0 - tl, y0 + sh});
    } else {
        c.L({{x0, y0}});
    }
    return c.oriented();
}

// A thin horizontal arm from x0 to x1 ending in a vertical beak serif `beak` long.
enum class Beak { Down, Up, Middle };

// Down: a top arm (y is the cap line), the serif hanging below. Up: a bottom arm (y is the baseline). Middle: a
// middle arm centred on y, its serif short and symmetric.
Contour Arm(double x0, double x1, double y, Beak beak, double length = 18.0)
{
    const double t = kThin;
    const double bw = 4.4; // width of the terminal serif
    const double bh = 9.0; // bracket run along the arm
    const double bv = 7.0; // and along the serif
    switch (beak) {
    case Beak::Down: {
        Contour c({x0, y});
        c.L({{x1, y}, {x1, y + length}, {x1 - bw, y + length - 1.2}});
        c.L({{x1 - bw, y + t + bv}}).Q({x1 - bw, y + t}, {x1 - bw - bh, y + t});
        c.L({{x0, y + t}});
        return c.oriented();
    }
    case Beak::Up: {
        Contour c({x0, y - t});
        c.L({{x1 - bw - bh, y - t}}).Q({x1 - bw, y - t}, {x1 - bw, y - t - bv});
        c.L({{x1 - bw, y - length + 1.2}, {x1, y - length}, {x1, y}, {x0, y}});
        return c.oriented();
    }
    case Beak::Middle:
        break;
    }
    const double h = length / 2;
    Contour c({x0, y - t / 2});
    c.L({{x1 - bw - bh * 0.7, y - t / 2}});
    c.Q({x1 - bw, y - t / 2}, {x1 - bw, y - h + 0.8}).L({{x1, y - h}, {x1, y + h}});
    c.L({{x1 - bw, y + h - 0.8}}).Q({x1 - bw, y + t / 2}, {x1 - bw - bh * 0.7, y + t / 2});
    c.L({{x0, y + t / 2}});
    return c.oriented();
}

// The top serif cap of a diagonal stroke whose left and right edges are `xl` and `xr` (x as a function of y),
// reaching `outL` and `outR` past them.
Contour DiagonalCap(const EdgeX& xl, const EdgeX& xr, double outL, double outR)
{
    const double y0 = 0.0;
    const double depth = 24.0;
    const double sh = kSerifH;
    const double b = kBracket;
    Contour c({xl(y0) - outL, y0});
    c.L({{xr(y0) + outR, y0}, {xr(y0) + outR, y0 + sh}});
    c.Q({xr(y0 + sh), y0 + sh}, {xr(y0 + sh + b), y0 + sh + b});
    c.L({{xr(y0 + depth), y0 + depth}, {xl(y0 + depth), y0 + depth}, {xl(y0 + sh + b), y0 + sh + b}});
    c.Q({xl(y0 + sh), y0 + sh}, {xl(y0) - outL, y0 + sh});
    return c.oriented();
}

} // namespace

Shape GlyphV(const VShape& v)
{
    const double th = v.thick != 0.0 ? v.thick : kStem * 1.2; // so the diagonal reads as heavy as a stem
    const double tn = v.thin != 0.0 ? v.thin : kThin * 1.2;
    const double yb = 100 + v.overshoot;
    const double ax = v.width / 2 + 2.0; // the apex sits a touch right (the thick stroke's weight)
    const Point loTop{0.0, 0.0};
    const Point loBot{ax - v.apexFlat / 2, yb}; // outer left edge
    const Point roTop{v.width, 0.0};
    const Point roBot{ax + v.apexFlat / 2, yb}; // outer right edge
    const Point liTop{th, 0.0};
    const Point liBot{ax - v.apexFlat / 2 + th, yb};
    const Point riTop{v.width - tn, 0.0};
    const Point riBot{ax + v.apexFlat / 2 - tn, yb};
    const Point crotch = Intersect(liTop, liBot, riTop, riBot);
    Shape out{Polygon({loTop, liTop, crotch, riTop, roTop, roBot, loBot}).oriented()};
    if (v.serifs) {
        out.push_back(DiagonalCap(LineX(loTop, loBot), LineX(liTop, liBot), kSerifOut + 1, kSerifOut - 1));
        out.push_back(DiagonalCap(LineX(riTop, riBot), LineX(roTop, roBot), kSerifOut - 1.5, kSerifOut));
    }
    return out;
}

Shape GlyphE()
{
    const double s = kStem;
    return {
        Stem(0, 0.0, 100.0, {true, false, true, false}),
        Arm(s - 1, 50, 0, Beak::Down),
        Arm(s - 1, 44, 49.5, Beak::Middle, 13),
        Arm(s - 1, 54, 100, Beak::Up, 20),
    };
}

Shape GlyphI()
{
    return {Stem(0, 0.0, 100.0, {})};
}

Shape GlyphT()
{
    const double width = 64.0;
    const double x0 = (width - kStem) / 2;
    const Contour bar = Arm(0, width / 2 + 1, 0, Beak::Down, 17);
    // the left half is the right half mirrored
    const auto mirror = [&](Point p) { return Point{width - p.x, p.y}; };
    Contour left(mirror(bar.start()));
    for (const Segment& s : bar.segments()) {
        if (s.kind == Segment::Kind::Line) {
            left.L({mirror(s.to)});
        } else {
            left.Q(mirror(s.c1), mirror(s.to));
        }
    }
    return {bar.oriented(), left.oriented(), Stem(x0, 0.0, 100.0, {false, false, true, true})};
}

Shape GlyphR()
{
    const double s = kStem;
    const double t = kThin;
    Shape out{Stem(0, 0.0, 100.0, {true, false, true, true})};
    const double jy = 52.0;         // the bowl joins the stem a touch above the middle
    const double ox = 58.0;         // the bowl's outer right
    const double ix = ox - s - 1.0; // and inner right
    Contour outer({s - 2, 0});
    outer.L({{30, 0}}).C({48, 0}, {ox, 9}, {ox, 25.5}).C({ox, 42}, {47, jy}, {30, jy}).L({{s - 2, jy}});
    Contour hole({s, t});
    hole.L({{s, jy - t}, {29, jy - t}}).C({38.5, jy - t}, {ix, 39}, {ix, 25.5}).C({ix, 13}, {38.5, t}, {29, t});
    out.push_back(outer.oriented(true));
    out.push_back(hole.oriented(false));
    // the leg: from the bowl's junction down to a flared foot on the right
    const Point lTop{23.0, jy - 3};
    const Point rTop{37.5, jy - 3};
    const Point lBot{50.0, 100.0};
    const Point rBot{66.0, 100.0};
    Contour leg(lTop);
    leg.L({rTop, {rBot.x - 2, 100 - kSerifH - 3}});
    leg.Q({rBot.x - 1, 100 - kSerifH}, {rBot.x + 6, 100 - kSerifH}).L({{rBot.x + 6, 100}, lBot});
    out.push_back(leg.oriented());
    return out;
}

Shape GlyphY()
{
    const double width = 72.0;
    const double s = kStem;
    const double cx = width / 2 + 1;
    const double jy = 54.0;
    const double x0 = cx - s / 2;
    const double th = s * 1.2;
    const double tn = kThin * 1.2;
    // the arms meet over the stem
    const Point loTop{0.0, 0.0};
    const Point liTop{th, 0.0};
    const Point roTop{width, 0.0};
    const Point riTop{width - tn, 0.0};
    const Point loBot{x0, jy};
    const Point roBot{x0 + s + 0.5, jy};
    const Point liEnd{x0 + s, jy};
    const Point riEnd{x0 + 1.5, jy};
    const Point crotch = Intersect(liTop, liEnd, riTop, riEnd);
    return {
        Polygon({loTop, liTop, crotch, riTop, roTop, roBot, loBot}).oriented(),
        Stem(x0, jy - 6, 100.0, {false, false, true, true}),
        DiagonalCap(LineX(loTop, loBot), LineX(liTop, liEnd), kSerifOut + 1, kSerifOut - 1),
        DiagonalCap(LineX(riTop, riEnd), LineX(roTop, roBot), kSerifOut - 1.5, kSerifOut),
    };
}

Word VerityPaths(double track, double x, double y, double k)
{
    // advances chosen optically (serif-to-serif gaps, the diagonals tucked in)
    struct Placed {
        Shape shape;
        double dx;
    };
    const std::array<std::pair<Shape (*)(), double>, 6> layout{{
        {[] { return GlyphV(); }, 0.0},
        {GlyphE, 86.0},
        {GlyphR, 168.0},
        {GlyphI, 268.0},
        {GlyphT, 314.0},
        {GlyphY, 398.0},
    }};
    std::vector<Placed> letters;
    Shape all;
    for (std::size_t i = 0; i < layout.size(); ++i) {
        const auto& [glyph, x0] = layout[i];
        Placed p{glyph(), x0 + static_cast<double>(i) * track};
        for (const Contour& c : p.shape) {
            all.push_back(c.shifted(p.dx));
        }
        letters.push_back(std::move(p));
    }
    const Box bb = BoundingBox(all);
    Word word;
    for (const Placed& p : letters) {
        Shape moved;
        for (const Contour& c : p.shape) {
            moved.push_back(c.shifted(p.dx - bb.x0));
        }
        word.letters.push_back(PathData(moved, x, y, k));
    }
    word.width = (bb.x1 - bb.x0) * k;
    return word;
}

// ---------------------------------------------------------------- the small line

std::string TransformPath(std::string_view d, double k, double dx, double dy)
{
    // the tokens: a command letter, or a number -?(digits[.digits*] | .digits)
    std::vector<std::string_view> tokens;
    const auto digit = [&](std::size_t i) { return i < d.size() && d[i] >= '0' && d[i] <= '9'; };
    for (std::size_t i = 0; i < d.size();) {
        if (std::string_view("MLHVCSQTZ").find(d[i]) != std::string_view::npos) {
            tokens.push_back(d.substr(i, 1));
            ++i;
            continue;
        }
        const std::size_t begin = i;
        std::size_t j = d[i] == '-' ? i + 1 : i;
        if (digit(j)) {
            while (digit(j)) {
                ++j;
            }
            if (j < d.size() && d[j] == '.') {
                ++j;
                while (digit(j)) {
                    ++j;
                }
            }
        } else if (j < d.size() && d[j] == '.' && digit(j + 1)) {
            ++j;
            while (digit(j)) {
                ++j;
            }
        } else {
            ++i; // not part of a token
            continue;
        }
        tokens.push_back(d.substr(begin, j - begin));
        i = j;
    }
    const auto number = [](std::string_view t) {
        // from_chars takes no leading '.' after a '-' on every library: read the sign apart
        const bool negative = t.front() == '-';
        std::string text(negative ? t.substr(1) : t);
        if (text.front() == '.') {
            text.insert(text.begin(), '0');
        }
        double v = 0.0;
        std::from_chars(text.data(), text.data() + text.size(), v);
        return negative ? -v : v;
    };
    const auto isCommand = [](std::string_view t) { return t.front() >= 'A' && t.front() <= 'Z'; };
    std::string out;
    char command = 0;
    for (std::size_t i = 0; i < tokens.size();) {
        if (isCommand(tokens[i])) {
            command = tokens[i].front();
            out += tokens[i];
            ++i;
            continue;
        }
        if (command == 'H') {
            out += Num(number(tokens[i]) * k + dx);
            ++i;
        } else if (command == 'V') {
            out += Num(number(tokens[i]) * k + dy);
            ++i;
        } else {
            if (i + 1 >= tokens.size() || isCommand(tokens[i + 1])) {
                throw std::runtime_error("a path's point has no y");
            }
            out += Num(number(tokens[i]) * k + dx) + " " + Num(number(tokens[i + 1]) * k + dy);
            i += 2;
        }
        if (i < tokens.size() && !isCommand(tokens[i])) {
            out += " ";
        }
    }
    return out;
}

namespace {

// A monoline capital on the cap-18 grid: its centre-line path and its advance.
struct MonoGlyph {
    char letter;
    std::string_view d;
    double width;
};

constexpr std::array<MonoGlyph, 7> kMono{{
    {'E', "M10 0H0V18H10M0 9H8.6", 10},
    {'N', "M0 18V0L13 18V0", 13},
    {'D', "M0 0V18H4.6C10.2 18 14 14.6 14 9S10.2 0 4.6 0Z", 14},
    {'L', "M0 0V18H9.6", 9.6},
    {'S',
     "M10.6 3.2C9.6 1.2 7.8 0 5.4 0C2.6 0 .7 1.7 .7 4.5C.7 7.4 3 8.3 5.7 9C8.6 9.7 11 10.8 11 13.6C11 16.4 8.8 18 "
     "5.6 18C3 18 1 16.8 0 14.6",
     11},
    {'O', "M9 0C14 0 18 4 18 9S14 18 9 18S0 14 0 9S4 0 9 0Z", 18},
    {'I', "M0 0V18", 0},
}};

const MonoGlyph& Mono(char c)
{
    for (const MonoGlyph& g : kMono) {
        if (g.letter == c) {
            return g;
        }
    }
    throw std::runtime_error(std::string("no monoline capital for '") + c + "'");
}

} // namespace

std::pair<std::string, double> MonoLine(std::string_view text, double width, double cap, double x, double y,
                                        double weight)
{
    const double k = cap / 18.0;
    const double span = width / k; // on the cap-18 grid
    // the letters' spacing makes the line span exactly: a space is two letter gaps
    double glyphs = 0.0;
    double letters = 0.0;
    double spaces = 0.0;
    for (const char c : text) {
        if (c == ' ') {
            spaces += 1.0;
        } else {
            glyphs += Mono(c).width;
            letters += 1.0;
        }
    }
    const double wordGap = 1.0; // extra gaps for a space
    const double track = (span - glyphs) / ((letters - 1) + spaces * wordGap);
    std::string d;
    double at = 0.0;
    for (const char c : text) {
        if (c == ' ') {
            at += track * wordGap;
            continue;
        }
        const MonoGlyph& g = Mono(c);
        d += TransformPath(g.d, k, x + at * k, y);
        at += g.width + track;
    }
    return {d, weight * k};
}

// ---------------------------------------------------------------- the mark

namespace {

Point MoonCut(const MarkDesign& m)
{
    const double a = m.angle * (std::numbers::pi / 180.0);
    return {m.c1.x + m.d * std::cos(a), m.c1.y + m.d * std::sin(a)};
}

// The two points where the circles (c1, r1) and (c2, r2) cross.
std::pair<Point, Point> CircleHits(Point c1, double r1, Point c2, double r2)
{
    const double dx = c2.x - c1.x;
    const double dy = c2.y - c1.y;
    const double d = std::hypot(dx, dy);
    const double a = (r1 * r1 - r2 * r2 + d * d) / (2 * d);
    const double h = std::sqrt(r1 * r1 - a * a);
    const double px = c1.x + a * dx / d;
    const double py = c1.y + a * dy / d;
    return {{px + h * dy / d, py - h * dx / d}, {px - h * dy / d, py + h * dx / d}};
}

// A floored modulo: the result takes the sign of `m`.
double Modulo(double v, double m)
{
    double r = std::fmod(v, m);
    if (r != 0.0 && ((m < 0) != (r < 0))) {
        r += m;
    }
    return r;
}

// The SVG arc flags (large-arc, sweep) of the arc of the circle at c from `start` to `end` that passes `via`.
std::pair<int, int> ArcFlags(Point c, Point start, Point end, Point via)
{
    const auto angle = [&](Point p) { return std::atan2(p.y - c.y, p.x - c.x); };
    const double tau = 2 * std::numbers::pi;
    const double a0 = angle(start);
    const double spanCw = Modulo(angle(end) - a0, tau); // sweep 1: the angle increasing
    const double viaCw = Modulo(angle(via) - a0, tau);
    if (viaCw < spanCw) {
        return {spanCw > std::numbers::pi ? 1 : 0, 1};
    }
    const double spanCcw = tau - spanCw;
    return {spanCcw > std::numbers::pi ? 1 : 0, 0};
}

// The crescent: the disc (c1, r1) less the disc (c2, r2), scaled by k and moved by (dx, dy).
std::string Crescent(Point c1, double r1, Point c2, double r2, double k, double dx, double dy)
{
    const auto [p1, p2] = CircleHits(c1, r1, c2, r2);
    const double d = std::hypot(c2.x - c1.x, c2.y - c1.y);
    const double ux = (c2.x - c1.x) / d;
    const double uy = (c2.y - c1.y) / d;
    const Point far{c1.x - ux * r1, c1.y - uy * r1};
    const Point near{c2.x - ux * r2, c2.y - uy * r2};
    const auto [la1, sw1] = ArcFlags(c1, p1, p2, far);
    const auto [la2, sw2] = ArcFlags(c2, p2, p1, near);
    const auto t = [&](Point p) { return Point{p.x * k + dx, p.y * k + dy}; };
    const auto arc = [](double r, int large, int sweep) {
        return "A" + Num(r) + " " + Num(r) + " 0 " + std::to_string(large) + " " + std::to_string(sweep) + " ";
    };
    return "M" + Pt(t(p1)) + arc(r1 * k, la1, sw1) + Pt(t(p2)) + arc(r2 * k, la2, sw2) + Pt(t(p1)) + "Z";
}

} // namespace

Box MarkBox(const MarkDesign& m, const Shape& v)
{
    const Point c2 = MoonCut(m);
    std::vector<double> xs;
    std::vector<double> ys;
    // the moon's lit rim: its outer circle where the cut leaves it, sampled every half degree
    for (int i = 0; i < 720; ++i) {
        const double t = i * std::numbers::pi / 360;
        const double x = m.c1.x + m.r1 * std::cos(t);
        const double y = m.c1.y + m.r1 * std::sin(t);
        if (std::hypot(x - c2.x, y - c2.y) >= m.r2 - 1e-6) {
            xs.push_back(x);
            ys.push_back(y);
        }
    }
    const Box b = BoundingBox(v);
    xs.insert(xs.end(), {b.x0 * m.vk + m.vx, b.x1 * m.vk + m.vx});
    ys.insert(ys.end(), {b.y0 * m.vk + m.vy, b.y1 * m.vk + m.vy});
    return {*std::min_element(xs.begin(), xs.end()), *std::min_element(ys.begin(), ys.end()),
            *std::max_element(xs.begin(), xs.end()), *std::max_element(ys.begin(), ys.end())};
}

MarkPaths FitMark(double size, double cx, double cy, const MarkDesign& m, const Shape& v)
{
    const Box b = MarkBox(m, v);
    const double k = size / std::max(b.x1 - b.x0, b.y1 - b.y0);
    const double dx = cx - (b.x0 + b.x1) / 2 * k;
    const double dy = cy - (b.y0 + b.y1) / 2 * k;
    return {Crescent(m.c1, m.r1, MoonCut(m), m.r2, k, dx, dy), PathData(v, m.vx * k + dx, m.vy * k + dy, m.vk * k),
            m.gap * k};
}

} // namespace verity::branding
