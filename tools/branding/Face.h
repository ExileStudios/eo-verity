// A typeface's outlines for the characters the artwork sets, so its words are paths and no SVG needs a font.
//
// The face is Inter 4.1 (SIL Open Font License 1.1; tools/branding/LICENSE-Inter.txt), Medium for the Play / Host
// strip's lines and SemiBold for its labels, with two of its own character variants: cv08 (a capital I with serifs)
// and cv05 (a lowercase l with a tail), so I, l and 1 never look alike. InterOutlines.cpp holds the outlines and the
// kerning, written by `verity-branding faces DIR` from the release's static TTFs, each checked by SHA-256
// (kInterFonts); it is generated, never edited.
#pragma once

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace verity::branding {

class Sfnt;

// A glyph: its character, its advance and its outline (font units, y down, the baseline at y 0).
struct FaceGlyph {
    char32_t c;
    int advance;
    std::string_view d;
};

// The kerning of a pair of characters, in font units.
struct KernPair {
    char32_t left;
    char32_t right;
    int adjust;
};

struct Face {
    std::string_view name;
    int unitsPerEm;
    int capHeight;
    std::span<const FaceGlyph> glyphs;
    std::span<const KernPair> kerning;
};

const Face& InterMedium();
const Face& InterSemiBold();

// True when the face has every character of `text` (UTF-8).
bool Typesettable(const Face& face, std::string_view text);

// `text` (UTF-8) set in the face at cap height `cap`, kerned, its letters `tracking` x `cap` further apart: one path,
// its cap line at y 0 and its origin at x 0; and its width (the advances). Throws std::runtime_error when the face
// lacks a character.
struct SetLine {
    std::string d;
    double width = 0.0;
};
SetLine Typeset(const Face& face, std::string_view text, double cap, double tracking = 0.0);

// A pinned font file of the face: its file name, its SHA-256, and the function InterOutlines.cpp defines for it.
struct PinnedFont {
    std::string_view file;
    std::string_view sha256;
    std::string_view function;
    std::string_view name;
};

// Inter 4.1's Medium and SemiBold (extras/ttf/ of github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip).
extern const std::array<PinnedFont, 2> kInterFonts;

// InterOutlines.cpp's text: for each of `fonts` (with its pin), the glyphs of `characters` (after the cv05 and cv08
// substitutions) and the kerning of every pair of them that has one.
struct LoadedFont {
    PinnedFont pin;
    const Sfnt* font;
};
std::string FaceSource(const std::vector<LoadedFont>& fonts, std::u32string_view characters);

// The characters of `text` (UTF-8); throws std::runtime_error on malformed UTF-8.
std::u32string Utf32(std::string_view text);

} // namespace verity::branding
