// verity-release font-compare: two folders of .eofont faces compared glyph by glyph, with a sample of each face the
// client uses drawn from both (docs/client/ADAPTATIONS.md, "The release's fonts").
//
//   verity-release font-compare ORIGINAL OTHER [--png FILE] [--json FILE]
//
// For each face the client sets (UsedFaces), over the printable Windows-1252 characters: how many glyphs are
// identical (same advance, offset and pixels), how many differ only in their pixels, and how many have another
// advance (which moves the text after them); and the face's cell height and ascent. --png draws, per face at 2x, a
// sample line in the original, in the other, and their difference (red: ink only in the original, blue: ink only in
// the other).
#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace verity::release::fontcompare {

namespace fs = std::filesystem;

struct Glyph {
    int advance = 0;
    int left = 0;
    int width = 0;
    int rows = 0;
    std::string pixels; // width * rows bytes, nonzero where there is ink
    bool operator==(const Glyph&) const = default;
};

struct Face {
    int height = 0;
    int ascent = 0;
    int overhang = 0;
    std::vector<Glyph> glyphs; // the 256 Windows-1252 characters
};

// The faces the client's code sets (client/game: Font->Name, Font->Size, fsBold), as (file stem, label).
const std::vector<std::pair<std::string, std::string>>& UsedFaces();

// An .eofont file (platform/include/verity/text/FontLibrary.h).
Face ReadFace(const fs::path& path);

struct Comparison {
    int glyphs = 0;
    int identical = 0;
    int pixelsOnly = 0;
    int otherAdvance = 0;
    std::pair<int, int> height;
    std::pair<int, int> ascent;
    std::pair<int, int> sampleWidth;
};

Comparison Compare(const Face& original, const Face& other);

// The sample line's width in `face`: its characters' advances and the face's overhang.
int LineWidth(const Face& face);

using Rgb = std::array<unsigned char, 3>;
// The comparison sheet: for each pair, the sample in the original, in the other, and their difference, at 2x.
std::vector<std::vector<Rgb>> Sheet(const std::vector<std::pair<Face, Face>>& pairs);

// An RGB image as a PNG file's bytes (8 bits a channel, no filter, zlib level 9).
std::string Png(const std::vector<std::vector<Rgb>>& pixels);

// verity-release font-compare's arguments; returns the exit code.
int CompareCommand(const std::vector<std::string>& arguments);

} // namespace verity::release::fontcompare
