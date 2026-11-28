// EO Verity's identity geometry: the crescent+V mark and the VERITY letterforms, as plain SVG path data, so every
// deliverable is drawn from one source (branding/brand.md). Coordinates are written rounded to 0.1 (Number.h).
//
// The letters are Roman capitals of cap height 100 (y 0 is the cap line, y 100 the baseline; y grows down, as on
// screen). The mark is designed on a 256 board: a moon in front, the serif V cradled in it.
#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::branding {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

// One segment of a contour: a line, a quadratic or a cubic curve to `to`.
struct Segment {
    enum class Kind { Line, Quad, Cubic };
    Kind kind = Kind::Line;
    Point c1; // the control point (quadratic), the first control point (cubic)
    Point c2; // the second control point (cubic)
    Point to;
};

// A closed contour from `start` through its segments back to `start`.
class Contour {
public:
    explicit Contour(Point start) : start_(start) {}

    Contour& L(std::initializer_list<Point> ps);
    Contour& Q(Point c, Point p);
    Contour& C(Point c1, Point c2, Point p);

    Point start() const { return start_; }
    const std::vector<Segment>& segments() const { return segments_; }

    // The start, then every segment's control points and end, in order.
    std::vector<Point> points() const;
    // The shoelace area of points(): above zero when the contour runs clockwise on screen (y down).
    double area() const;
    // The same outline, run the other way.
    Contour reversed() const;
    // This contour running clockwise (`clockwise`) or anticlockwise.
    Contour oriented(bool clockwise = true) const;
    // Moved by (dx, dy).
    Contour shifted(double dx, double dy = 0.0) const;
    // The SVG path data, every point scaled by `k` and then moved by (dx, dy): M, then H or V for a line along an axis
    // (judged on the unscaled points), L, Q or C, and Z.
    std::string d(double dx = 0.0, double dy = 0.0, double k = 1.0) const;

private:
    Point start_;
    std::vector<Segment> segments_;
};

using Shape = std::vector<Contour>;

// The contours' path data, one after another.
std::string PathData(const Shape& contours, double dx = 0.0, double dy = 0.0, double k = 1.0);

// The smallest box around every point of the contours (control points too).
struct Box {
    double x0 = 0.0;
    double y0 = 0.0;
    double x1 = 0.0;
    double y1 = 0.0;
};
Box BoundingBox(const Shape& contours);

// ---------------------------------------------------------------- letters

// The serif V's proportions. The wordmark and the mark use the defaults; the favicon's simplified V is wider,
// heavier and has no serifs.
struct VShape {
    double width = 74.0;
    double thick = 0.0; // horizontal width of the thick diagonal; 0 = 1.2 stems
    double thin = 0.0;  // of the thin one; 0 = 1.2 hairlines
    double apexFlat = 2.0;
    double overshoot = 2.0;
    bool serifs = true;
};

// Roman V: thick left diagonal, thin right diagonal, a near-sharp apex.
Shape GlyphV(const VShape& v = {});
Shape GlyphE();
Shape GlyphI();
Shape GlyphT();
Shape GlyphR();
Shape GlyphY();

// The word VERITY: one path per letter, the letters spaced by `track` beyond their optical advances, the word's
// left edge moved to x 0, then scaled by `k` and moved by (x, y); and the word's width, scaled.
struct Word {
    std::vector<std::string> letters;
    double width = 0.0;
};
Word VerityPaths(double track, double x, double y, double k);

// ---------------------------------------------------------------- the small line

// `d` (a path of absolute M L H V C S Q T Z commands) scaled by `k` and moved by (dx, dy). Numbers may be written
// "-1.5", "3." or ".5"; anything else between them (spaces, commas) is dropped, and one space goes between numbers.
std::string TransformPath(std::string_view d, double k, double dx, double dy);

// A line of monoline capitals (ENDLESS ONLINE) drawn as centre-line strokes: one path, cap height `cap`, spanning
// `width` exactly (on the centre lines), its top-left at (x, y). Returns the path and its stroke width (`weight` on
// the cap-18 design grid).
std::pair<std::string, double> MonoLine(std::string_view text, double width, double cap, double x, double y,
                                        double weight);

// ---------------------------------------------------------------- the mark

// The mark's design: the moon is the disc (c1, r1) less the disc of radius r2 at distance d in direction `angle`
// (degrees); the V is scaled by vk with its corner at (vx, vy); `gap` is the cut around the moon.
struct MarkDesign {
    Point c1{124.0, 126.0};
    double r1 = 104.0;
    double angle = -62.0;
    double d = 31.0;
    double r2 = 100.0;
    double vk = 1.32;
    double vx = 76.0;
    double vy = 76.0;
    double gap = 7.0;
};

// The bounding box of the moon's lit part and the V.
Box MarkBox(const MarkDesign& design = {}, const Shape& v = GlyphV());

struct MarkPaths {
    std::string moon;
    std::string v;
    double gap = 0.0; // the gap's width, scaled
};

// The crescent and the V, fitted so the larger side of the mark's box is `size` and its centre lands on (cx, cy).
MarkPaths FitMark(double size, double cx, double cy, const MarkDesign& design, const Shape& v);

} // namespace verity::branding
