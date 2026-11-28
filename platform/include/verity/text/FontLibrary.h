// The fonts GDI drew the client's text with, as glyph bitmaps taken from GDI on the user's machine by the asset
// step (SEMANTICS.md #18). A face is one (name, point size, bold) combination the client uses; each glyph is the
// coverage GDI produced for one Windows-1252 character, with GDI's advance width.
//
// .eofont file, little-endian: "EOFN", u32 version (1), u8 name length + name bytes, i32 point size, u8 bold,
// i32 height, i32 ascent, i32 underline_top, i32 underline_thickness, i32 overhang, then 256 glyphs of i32
// advance, i32 left, i32 width, i32 height and width * height coverage bytes. Advances exclude the overhang.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace verity::text {

struct Glyph {
    int advance = 0;                    // pixels the pen moves (GDI's ABC width sum)
    int left = 0;                       // offset of the bitmap from the pen position (GDI's A width)
    int width = 0;                      // bitmap size
    int height = 0;                     // equals the face's cell height
    std::vector<std::uint8_t> coverage; // width * height values, 0 = background, 255 = ink
};

struct FaceMetrics {
    int height = 0;        // cell height: tmHeight
    int ascent = 0;        // tmAscent
    int underline_top = 0; // first row of the underline GDI draws, from the top of the cell
    int underline_thickness = 1;
    int overhang = 0; // tmOverhang: extra width GDI adds once per string (synthesized bold)
};

class FontFace {
public:
    FontFace(FaceMetrics metrics, std::vector<Glyph> glyphs);

    const FaceMetrics& metrics() const { return metrics_; }
    // The glyph of a Windows-1252 byte (GDI's default character when the font has none).
    const Glyph& Get(unsigned char character) const { return glyphs_[character]; }
    // GDI's GetTextExtentPoint32 width of a string.
    int Width(const std::string& text) const;

private:
    FaceMetrics metrics_;
    std::vector<Glyph> glyphs_; // 256 entries
};

class FontLibrary {
public:
    static FontLibrary& Instance();

    // The face for a TFont: name (case-insensitive), point size and weight. Underline is drawn by the canvas.
    // nullptr when the asset step did not provide it.
    const FontFace* Find(const std::string& name, int point_size, bool bold) const;
    void Add(const std::string& name, int point_size, bool bold, std::unique_ptr<FontFace> face);
    void Clear() { faces_.clear(); }

    // Reads one .eofont file (the asset step's format, below) and adds its face. False if it is not one.
    bool LoadFile(const std::string& path);
    // Loads every .eofont file in a folder; returns how many faces were added.
    int LoadFolder(const std::string& folder);

private:
    std::map<std::tuple<std::string, int, bool>, std::unique_ptr<FontFace>> faces_;
};

} // namespace verity::text
