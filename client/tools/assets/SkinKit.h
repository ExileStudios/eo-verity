#pragma once

// Synchro's console-kit canvas: the kit's pieces (head rows, wells, keys, scroll bars, level cells, hazard bands,
// the hex field) drawn at a bitmap's real size in a variant's colours, after the kit's own stylesheets. A bitmap
// with a painter (SkinKitTypes.cpp) is drawn whole by it; the others by SkinArt.cpp's operations.
#include "SkinArt.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace verity::tools::assets::synchro::kit {

// A variant's colours as the kit's pieces use them (the kit's tokens, its translucent ones blended on the fill
// they sit on), at full precision: the canvas rounds them for 16-bit screens when it finishes.
struct Colours {
    Colour bg;        // the ground: Original's body fill and wells, Modern's plate
    Colour surf;      // Original's head strips
    Colour card;      // Modern's panels
    Colour card2;     // Modern's beds and keys
    Colour line;      // soft dividers and rules
    Colour line2;     // frames (Original), field underlines (Modern)
    Colour acc;       // the accent: amber, gold, white
    Colour accmid;    // the accent's middle step
    Colour accdim;    // its dim step
    Colour accink;    // text on an accent fill
    Colour ink;       // values and titles
    Colour muted;     // captions
    Colour dim;       // meta and indexes (Modern)
    Colour mint;      // healthy, ready
    Colour alert;     // danger
    Colour alertink;  // text on a danger fill
    Colour alertfill; // a danger key's fill (Modern)
    Colour blue;
    Colour bluelit;
    Colour hazA;                // hazard stripes, or the hatch
    Colour hazB;                // Original's dark stripes
    std::array<Colour, 3> wire; // the hex field's wires, top to bottom
    double wireAlpha;           // their strength
    std::array<Colour, 3> cell; // the lit cluster: hot, mid, low
    bool original = false;      // framed, amber, capitals; else frameless cards
};

const Colours& ColoursOf(Variant variant);

// `fg` over `bg` at `alpha`.
Colour Blend(Colour fg, Colour bg, double alpha);

enum class Align : std::uint8_t { kLeft, kCentre, kRight };
enum class State : std::uint8_t { kNormal, kHover, kPressed, kDisabled };
enum class Kind : std::uint8_t { kSecondary, kPrimary, kDanger, kOutline };

class Canvas {
public:
    // A canvas the size of `original`, filled with `fill`.
    Canvas(const Picture& original, Variant variant, Colour fill);

    const Colours& c;
    const Variant variant;
    bool O() const { return c.original; }
    bool Mono() const { return variant == Variant::kMono; }
    int W() const { return width_; }
    int H() const { return height_; }

    // ----- primitives (inclusive corners, clipped to the bitmap)
    void Put(int x, int y, Colour colour);
    Colour Get(int x, int y) const;
    void Fill(int x0, int y0, int x1, int y1, Colour colour);
    void Frame(int x0, int y0, int x1, int y1, Colour colour, int width = 1);
    void HLine(int x0, int x1, int y, Colour colour);
    void VLine(int x, int y0, int y1, Colour colour);
    // a line between two points (Bresenham)
    void Line(int x0, int y0, int x1, int y1, Colour colour);
    // the rectangle made transparent
    void Clear(int x0, int y0, int x1, int y1);

    // ----- type: y is the top of the capitals
    static int TextWidth(const std::string& text, TypeRole role, Variant variant);
    int TextWidth(const std::string& text, TypeRole role) const { return TextWidth(text, role, variant); }
    int Cap(TypeRole role) const;
    int Text(int x, int y, const std::string& text, TypeRole role, Colour colour, Align align = Align::kLeft);
    // text centred in the rectangle
    void TextMid(int x0, int y0, int x1, int y1, const std::string& text, TypeRole role, Colour colour);
    // 1-bit text (sprites on transparency): its own shape, outlined in the ground when `outline`
    void TextSolid(int x, int y, const std::string& text, TypeRole role, Colour colour, bool outline,
                   Align align = Align::kLeft);

    // ----- the kit's pieces
    // stepped glow rings round (or inside) a rectangle: 25 % then 12 % of `colour` on `base`
    void Glow(int x0, int y0, int x1, int y1, Colour colour, Colour base, bool inward);
    // .eu-atf-band (Original: 6 / 6 stripes on a 2:1 slope, accent rules) or the hatch (Modern, Mono)
    void Hazard(int x0, int y0, int x1, int y1, bool red = false);
    // .eu-panel-head: a head row of height h with a title and an optional meta at the right
    void Head(int x0, int y0, int x1, int h, const std::string& title, const std::string& meta = "", bool dot = true);
    // the play cursor (Original) or the dot (Modern) before a caption whose capitals start at y
    void Marker(int x, int y, TypeRole role);
    // .eu-input: Original a framed well; Modern an underline (or a plain inset)
    void Well(int x0, int y0, int x1, int y1, bool underline = false);
    // .eu-btn
    void Button(int x0, int y0, int x1, int y1, const std::string& label, State state = State::kNormal,
                Kind kind = Kind::kSecondary, TypeRole role = TypeRole::kButton);
    // a 16 px wide scroll column, its thumb over rows t0..t1 (none when t1 < t0)
    void Scrollbar(int x0, int y0, int x1, int y1, int t0 = 0, int t1 = -1);
    // .eu-mtr-cells: n cells, the first `lit` lit
    void Cells(int x0, int y0, int n, int lit, Colour tone, int cw = 3, int gap = 1, int h = 5);
    // .eu-prog-track with a fill to `frac`
    void Progress(int x0, int y0, int x1, double frac, Colour tone);
    // the hex field in the rectangle, a lit cluster round (lx, ly) when lit
    void HexField(int x0, int y0, int x1, int y1, bool lit, int lx, int ly);
    // an icon by name (SkinIcons.cpp) centred in the rectangle, one colour
    void Icon(int x0, int y0, int x1, int y1, const std::string& name, Colour colour);
    // a grid of cells: outer frame and shared dividers (Original), wells on the card (Modern)
    void Grid(int x0, int y0, int columns, int rows, int pitchX, int pitchY);
    // the rectangle of `from` (a bitmap of the same size: the operations' drawing of a sprite sheet) copied in, its
    // transparency with it
    void Paste(const Picture& from, int x0, int y0, int x1, int y1);

    // The bitmap: rounded for 16-bit screens, no opaque pure black. Transparent where the original is (its thin
    // holes filled) or where the canvas was cleared; with `ownShape`, only where the canvas is transparent.
    Picture Finish(bool ownShape = false) const;

private:
    int Grain(int x, int y) const;    // the post layer's grain at a pixel, in 15-bit steps (Modern, Mono)
    int Vignette(int x, int y) const; // its vignette, on the 640 x 480 screens

    const Picture& original_;
    int width_;
    int height_;
    std::vector<Colour> pixels_;
    std::vector<std::uint8_t> opaque_;
};

// The kit painter for bitmap `id` of `library`; false when it has none.
bool Paint(int library, std::uint32_t id, const Picture& original, Variant variant, Picture& out);
// Whether a bitmap has a kit painter, and whether that painter draws the bitmap's own shape (sprites and keys on
// transparency) rather than keeping the original's.
bool Painted(int library, std::uint32_t id);
bool PaintedOwnShape(int library, std::uint32_t id);

} // namespace verity::tools::assets::synchro::kit
