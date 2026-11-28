// The command lines of verity-assets and verity-soundfont. Each runs under verity_toollib's
// ToolMain: a usage error is "PROGRAM: WHY" and exit 2, a failure "PROGRAM: WHY" and exit 1.
#pragma once

#include <string>
#include <vector>

namespace verity::tools::assets {

// The arguments after the program's name, as UTF-8 (on Windows from the wide command line).
std::vector<std::string> Utf8Arguments(int argc, char** argv);

// verity-assets [--from DIR] [--out DIR] [--server HOST:PORT | --site-server HOST:PORT] [--map-index DIR] [--music-bank
// FILE] [--fonts DIR]
//               [--text-quality Q] [--fonts-only] [--manifest-only]
int AssetsTool(const std::vector<std::string>& args, const char* version);

// verity-soundfont [--bank FILE] [--out DIR]: the music bank alone, for the music in assets/.
int SoundfontTool(const std::vector<std::string>& args, const char* version);

} // namespace verity::tools::assets
