// The command lines of verity-assets, verity-soundfont and verity-egfpatch. Each runs under verity_toollib's
// ToolMain: a usage error is "PROGRAM: WHY" and exit 2, a failure "PROGRAM: WHY" and exit 1, and every run ends with
// its "exit N" line.
#pragma once

#include <string>
#include <vector>

namespace verity::tools::assets {

// The arguments after the program's name, as UTF-8 (on Windows from the wide command line).
std::vector<std::string> Utf8Arguments(int argc, char** argv);

// verity-assets [--from DIR] [--out DIR] [--version 0.0.28|0.3.29k] [--update DIR]... [--overlay DIR]
//               [--server HOST:PORT | --site-server HOST:PORT] [--map-index DIR] [--music-bank FILE] [--fonts DIR]
//               [--text-quality Q] [--fonts-only] [--manifest-only]
int AssetsTool(const std::vector<std::string>& args, const char* version);

// verity-soundfont [--bank FILE] [--assets DIR] [--out DIR]: the music bank alone.
int SoundfontTool(const std::vector<std::string>& args, const char* version);

// verity-egfpatch GFX_FOLDER UPDATE_FOLDER: a 0.3 release's gfx-update/ bitmaps written into a folder's libraries.
int EgfpatchTool(const std::vector<std::string>& args, const char* version);

} // namespace verity::tools::assets
