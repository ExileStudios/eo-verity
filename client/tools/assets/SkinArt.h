// Synchro's art (Skin.h): every bitmap of 0.3.29K's interface libraries drawn fresh in one design language, a
// broadcast alarm console: a near-black ground, flat square panels framed in 1 px amber lines, amber headings and
// live values, warm white names, mint for nominal, vermilion alarms, hazard-striped bands and hex fields. From the
// client's own bitmap only its layout is taken: which pixels are drawn (the transparent black stays where it was),
// where its panels, wells and frame lines lie, and, for small sprites, which family of colour carries meaning (a hair
// colour swatch, a bar's fill). Every colour drawn is Synchro's own: panels, wells, frames, outlined and lit keys,
// scroll bars, icons and pixel art, and lettering in its own condensed pixel type (SkinSpec.cpp says what each
// bitmap's text, buttons, icons and pictures are, and where).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace verity::tools::assets::synchro {

// How far a button's lettering stays from its sides: clear of its 1 px rim, with air on the larger keys.
constexpr int ButtonInset(int w, int h)
{
    return w >= 40 && h >= 14 ? 3 : 2;
}

struct Colour {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

// A bitmap: its colours, row by row from the top, and which pixels are drawn (not the game's transparent black).
struct Picture {
    int width = 0;
    int height = 0;
    std::vector<Colour> pixels;
    std::vector<std::uint8_t> opaque;

    std::size_t At(int x, int y) const
    {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
    }
    bool Drawn(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height && opaque[At(x, y)] != 0; }
};

// What a bitmap is drawn as (SkinSpec.cpp).
enum class Base : std::uint8_t {
    kLayout,   // panels and wells where the original's lie, each drawn once; small sprites flat (variant 1: a dialog)
    kScene,    // a title screen: hazard bands, a field panel, the logo (variant: where its lit cluster sits)
    kHologram, // an illustration: a flat silhouette of its outline
    kEmblem,   // the crescent emblem: a new badge
    kPlain,    // a plain plate, for bitmaps whose content is all text
};

enum class OpKind : std::uint8_t {
    // text in the rectangle, in the kit's faces (TypeRole). a: 0 the largest size that fits, else at most 1 Label
    // (small), 2 Button (large), 3 Heading (huge), 4 Micro, 5 Display. b: style (0 the caption colour, 1 the ink, 2
    // muted, 3 alarm red, 4 green, 5 magenta, 6 blue, 7 steel, 8 yellow, 9 cyan: the colours that carry meaning in the
    // game's own lettering, such as damage numbers); + 10 also clears sprites under it; + 20 the letters are the
    // bitmap's own shape (text on transparent: the rectangle cleared to transparent, the letters drawn, outlined). c:
    // 0 centre, 1 left, 2 right; + 10 a name, row or field label, in sentence case where the variant sets it
    kText,
    // the buttons in the rectangle, one per drawn area (the original's own button shapes), in rows from the top; text
    // holds each row's label, '|' between rows; a: the columns, the second one the hover state
    kButtonGrid,
    // the same for icon buttons: text holds each row's icon name
    kIconGrid,
    kButton,  // a button plate (a: 0 normal, 1 hover, 2 pressed)
    kIcon,    // an icon (text: its name; a: 0 normal, 1 hover) on a small button
    kStripes, // hazard stripes
    kWell,    // a recessed well
    kClear,   // the rectangle back to plain plate (the original's detail there dropped)
    kLogo,    // the game's name as a logo
    kErase,   // the rectangle made transparent, for a sheet of sprites drawn new in it
    // a piece of pixel art (text: its name, ArtRows) with its top left at x, y, outlined in near-black unless a is 1;
    // it is the bitmap's own shape (drawn where it falls)
    kArt,
    // each drawn part of the original wholly in the rectangle, kept as its shape and filled in Synchro's manner: a:
    // 0 a hatched marker (a minimap diamond), 1 a bar (lit top, dark bottom), 2 a gem (a round light), 3 a dashed line
    // (a trace of the original's thin lines and dots); b: the colour (an art palette letter), 0 the part's own family
    kFill,
    // an emote's frame drawn in its 50 x 50 cell at x, y: a the emote (0 to 14, in the strip's order), b the frame
    kEmote,
    // a scroll bar painted into a panel, its up key at the top of the rectangle, its down key at the bottom (each
    // 15 high) and its track between
    kScroll,
    // a scroll bar's part, the bitmap's own: a 0 up key, 1 down key, 2 thumb, 3 a slider's knob, 4 track; b 1 pressed
    kScrollPart,
    // a rank badge, the bitmap's own: an outlined plate in colour b (an art palette letter), a chevrons (1 or 2; 3 a
    // filled plate with dark lettering), text its code in the smallest type
    kBadge,
    // a damage digit in its cell, the bitmap's own: text the digit, drawn as a segment display in colour b (an art
    // palette letter), outlined
    kDigits,
    // a level gauge's track in the rectangle in colour b (an art palette letter): a 0 unlit segments, 1 lit
    // segments, 2 an unlit bar, 3 a lit bar
    kSegments,
    // a grid of a columns and b rows of cells in the rectangle, its lines at even steps: Original one outer frame and
    // shared soft dividers, the cells the ground; Modern and Mono the cells as insets with the card between them
    kGrid,
    // a header strip across the rectangle, a 1 px line under it (Original); a plain run of the card (Modern, Mono)
    kHeader,
};

struct Op {
    OpKind kind;
    int x;
    int y;
    int w;
    int h;
    const char* text = "";
    int a = 0;
    int b = 0;
    int c = 0;
};

struct BitmapSpec {
    int library;
    std::uint32_t id;
    Base base;
    int variant;
    std::vector<Op> ops;
};

// The spec of bitmap `id` of library `library`; a kLayout spec with no operations when there is none.
const BitmapSpec& SpecOf(int library, std::uint32_t id);
// Every spec, for the tests.
const std::vector<BitmapSpec>& Specs();

// The pixel type's glyphs: 5 x 7 (rows of '#' and '.'), and 3 x 5 for the smallest labels; empty when none.
const std::vector<std::string>& Glyph5x7(char c);
const std::vector<std::string>& Glyph3x5(char c);
// An icon by name: 13 x 11 rows of '#' (body), '+' (highlight) and '.'; empty when unknown.
const std::vector<std::string>& IconRows(const std::string& name);
// Every icon's name, for the tests.
std::vector<std::string> IconNames();
// A piece of pixel art by name: rows of palette letters (ArtColour), '.' for nothing; empty when unknown.
const std::vector<std::string>& ArtRows(const std::string& name);
// Every piece's name, for the tests.
std::vector<std::string> ArtNames();
// The colour of an art palette letter; false when the letter is not in the palette.
bool ArtColour(char letter, Colour& colour);

// The theme's variants, after the console kit's three themes: Original (black, amber, capitals), Modern (charcoal,
// gold, sentence case, muted frames) and Mono (greys, lit in white).
enum class Variant : std::uint8_t { kOriginal, kModern, kMono };

// The type's roles, after the console kit's (SkinGlyphs.cpp): Micro for indexes, codes and counters, Label for
// captions, head rows and small keys, Body for names and sentences, Row for list rows in capitals (Original; Body
// elsewhere), Button, Heading for titles and the main menu's keys, Value for readout numerals, Display for the
// title's wordmark.
enum class TypeRole : std::uint8_t { kMicro, kLabel, kBody, kRow, kButton, kHeading, kValue, kDisplay };

// A glyph: its character, the ink's offset from the pen, the pen's advance in 64ths of a pixel, the ink's width, the
// ink's first row below the top of the capitals (negative above it), and its coverage row by row ('0' none to 'f'
// full).
struct GlyphFaceData {
    char c;
    int left;
    int advance64;
    int width;
    int top;
    const char* rows;
};

// A face: its cap height, the tracking between glyphs, whether it has capitals only, and its glyphs in character
// order.
struct GlyphFace {
    int cap;
    int tracking;
    bool capsOnly;
    const GlyphFaceData* glyphs;
    std::size_t count;
};

// A glyph pixel's coverage, 0 to 15.
constexpr int GlyphLevel(char c)
{
    return c >= 'a' ? c - 'a' + 10 : c - '0';
}

// The face of a role in a variant: Original sets Barlow Condensed and Share Tech Mono, Modern and Mono Geist and
// Geist Mono (rasterised by glyphs/make_glyphs.py).
const GlyphFace& Face(TypeRole role, Variant variant);

// A variant's colours, the console kit's theme tokens by their kit names (tokens/make_tokens.py writes them into
// SkinTokens.cpp): the page, its surfaces, the accent and the ink on it, the frame lines, text, and the data colours.
struct Tokens {
    Colour bg, surface, surface2, accent, accentInk, border, borderSoft, ink, muted, mint, alert, alertLift, blue;
    Colour card, card2, line, line2, plate, off, white, grey, greyMid, greyDim;
    Colour gold, goldMid, goldDim, red, redFill, frame, frameMid, frameDim, blueLit;
};

// The tokens of `variant`, exact 8-bit values.
const Tokens& TokensOf(Variant variant);

// Synchro's bitmap for `original` (bitmap `id` of library `library`) in `variant`: the same size and transparency.
Picture Draw(int library, std::uint32_t id, const Picture& original, Variant variant = Variant::kOriginal);
// The same by the bitmap's operations (SkinSpec.cpp) alone, for the bitmaps the console kit's painters (SkinKit.h)
// leave to them: sprite sheets, pixel art, digits and badges.
Picture DrawBySpec(int library, std::uint32_t id, const Picture& original, Variant variant);
// The original's shape with its thin holes filled (the wooden skin's black grain and letter outlines, keyed out by the
// game); its wide windows stay transparent.
Picture WithoutThinHoles(const Picture& original);

} // namespace verity::tools::assets::synchro
