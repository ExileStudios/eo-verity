// Interface themes for 0.3.29K (its skins: client/game-0.3.29k/Filethemes.cpp). A theme is three files in
// gfx/themes/: NAME000.ini (its name, authors, target version and text colours), NAME001.egf in place of gfx001.egf
// (the menus) and NAME002.egf in place of gfx002.egf (the game's interface).
//
// Synchro (kSynchroThemes): every bitmap of the two libraries drawn fresh as a broadcast console (SkinArt.h), in three
// variants after the console kit's themes, Original, Modern and Mono, each a theme of its own. Each is drawn into a
// copy of the client's own library: the same resources, ids, sizes and pixel formats, so the game draws them as it
// draws any theme's. The game's transparent black is where the original's is (or, for text on transparent, where the
// new letters are), and no drawn pixel is black.
#pragma once

#include "SkinArt.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace verity::tools::assets {

// One variant as a theme: its file name stem (STEM000.ini, STEM001.egf, STEM002.egf) and its name in the game and in
// the web client's gear.
struct SynchroTheme {
    const char* stem;
    const char* name;
    synchro::Variant variant;
};

constexpr std::array<SynchroTheme, 3> kSynchroThemes{{
    {"synchro", "Synchro: Original", synchro::Variant::kOriginal},
    {"synchromodern", "Synchro: Modern", synchro::Variant::kModern},
    {"synchromono", "Synchro: Mono", synchro::Variant::kMono},
}};

// A DIB (a RT_BITMAP resource: the info header, its masks or palette, the pixels) with Synchro's art for bitmap `id`
// of library `library` (1 or 2) in `variant` in place of its pixels: the same bytes but the pixels. Formats: 16 bits
// (5-5-5, or the masks of BI_BITFIELDS), 24 and 32 bits. Anything else, or a DIB shorter than its header says, throws
// AssetError.
void SynchroDib(std::string& dib, int library, std::uint32_t id,
                synchro::Variant variant = synchro::Variant::kOriginal);

// The library (gfx001.egf for `library` 1, gfx002.egf for 2) with every bitmap redrawn in `variant` (SynchroDib);
// everything else byte for byte.
std::string SynchroLibrary(std::string_view egf, int library, synchro::Variant variant = synchro::Variant::kOriginal);

// A variant's ini file, in the format of the original's (gfx/themes/everendless000.ini).
std::string SynchroIni(const SynchroTheme& theme);

// The three themes written into `gfx`/themes/ from `gfx`'s gfx001.egf and gfx002.egf; returns how many bitmaps it
// drew. A missing library throws AssetError.
std::size_t WriteSynchro(const std::filesystem::path& gfx);

} // namespace verity::tools::assets
