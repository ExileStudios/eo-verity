// The client's two faces, drawn from freely licensed fonts, for the release's asset tools (no licensed font ships).
//
// The original drew its text with Windows' MS Sans Serif (a raster font, sserife.fon) and Arial. Neither may be
// redistributed. The release draws the same faces, through the same GDI path as the asset step (verity_fontgen), from:
//   MS Sans Serif  Wine's replacement sserife.fon (LGPL-2.1-or-later), Debian's fonts-wine 9.0~repack-4, its face
//                  renamed "VS Sans Serif" (same length; nothing else in the .fon changed) so that GDI cannot take
//                  the installed MS Sans Serif instead; strikes 13, 16 and 20 px, which cover the client's 7, 8 and
//                  10 pt
//   Arial          Liberation Sans 2.1.5 (SIL OFL 1.1), Debian's fonts-liberation 1:2.1.5-3, whose advance widths are
//                  Arial's; each face is then set in Arial's cell at that size (ArialCells: its height, ascent and
//                  underline, as GDI reports them), so every line keeps its height and baseline
// Both packages come from snapshot.debian.org at fixed versions, checked by SHA-256, and are kept in
// out/release-cache. The .eofont files are written with the licences and a README naming the sources and saying what
// was changed (docs/client/ADAPTATIONS.md, "The release's fonts", records where their pixels differ from the
// original's).
//
// The Wine face is LGPL, so its corresponding source goes with it (LGPL 2.1 section 4), in source/: from the same
// Debian release's source package (wine 9.0~repack-4, also pinned), fonts/ms_sans_serif.sfd (which sserife.fon is
// built from), fonts/genttf.ff and tools/sfnt2fon (the two build steps), Debian's patch to the .sfd, Wine's LICENSE
// and AUTHORS, and this project's two conversion programs (Fonts.cpp and client/tools/fontgen/FontGen.cpp).
#pragma once

#include "Archive.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace verity::release::fonts {

namespace fs = std::filesystem;

// A pinned download: where it is, its name in the cache, its SHA-256.
struct Source {
    const char* url;
    const char* name;
    const char* sha256;
};

extern const Source kWine;
extern const Source kLiberation;
extern const Source kWineSource;
extern const Source kWineDebian;
extern const Source kLgpl;

// Arial's cell at a size: tmHeight, tmAscent, the underline's top row and its thickness.
struct Cell {
    int height;
    int ascent;
    int underlineTop;
    int underlineThickness;
};

// Arial's cell at each size the asset step draws, (point size, bold), as GDI reported them for Arial on Windows 11
// at 96 dpi (numbers only; nothing of the font itself).
const std::map<std::pair<int, bool>, Cell>& ArialCells();

// `source`'s bytes, from the cache when it holds them with the right SHA-256, else downloaded (curl) into it.
std::string Fetch(const Source& source, const fs::path& cache);

// The files of a .deb's data archive (the ar member data.tar.xz).
std::vector<Entry> DebFiles(std::string_view deb);

// The file `name` of an archive read back (the last of that name, as tarfile finds it).
std::string Member(const std::vector<Entry>& archive, const std::string& name);

// Wine's sserife.fon with its face called VS Sans Serif: every copy of the name (the font directory, each strike and
// the module's description) is the same length, so no offset moves.
std::string RenamedSserife(std::string fon);

// An .eofont face moved into another cell: every glyph's rows shifted so the baselines meet, the cell's height,
// ascent and underline replaced. Ink the new cell cannot hold is an error, not a crop.
std::string InCell(std::string_view face, const Cell& cell);

// The Wine face's corresponding source and this project's conversion programs, into `folder` (emptied first).
void WriteSources(const fs::path& folder, const fs::path& repo, const fs::path& cache);

// Draws the faces into `out` with `fontgen`, then writes the README, the licences and source/. `say` gets
// verity_fontgen's output.
void Make(const fs::path& out, const fs::path& fontgen, const fs::path& repo,
          const std::function<void(std::string_view)>& say);

// verity-release fonts OUT [--fontgen EXE]; returns the exit code.
int FontsCommand(const std::vector<std::string>& arguments, const fs::path& repo);

} // namespace verity::release::fonts
