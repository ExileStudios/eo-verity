// verity-release: the release packages, what an operator downloads, made by one command from a clean tree
// (docs/OPERATING.md, "Releases"). It builds, then packs, into out/release/:
//   eo-verity-VERSION-server-windows-x64.zip   verity-server.exe, verity-dbtool.exe (preset windows-clang-release)
//   eo-verity-VERSION-server-linux-x64.tar.gz  verity-server, verity-dbtool (server/docker/Dockerfile, stage
//                                              release-bin)
//   eo-verity-VERSION-web.zip                  the operator release of the page (verity-clientdev build web
//                                              --operator): site/ the 0.0.28 client's, site-0.3.29k/ the 0.3.29K
//                                              client's, each a whole page
//   eo-verity-VERSION-tools-windows-x64.zip    the asset step (verity-assets, verity-soundfont, verity-egfpatch),
//   eo-verity-VERSION-tools-linux-x64.tar.gz   each built for its OS from the same builds as the server packages,
//                                              with the start-up lists and the client's faces drawn from freely
//                                              licensed fonts (Fonts.h)
//   SHA256SUMS                                 the packages' SHA-256
// A program that is not built (or has no CMake target yet) stops the release, named; nothing stands in for it.
// Each package also holds QUICKSTART.md (tools/release/), CHANGELOG.md, VERSION, its example configs, and every
// LICENSE*, NOTICE*, THIRD_PARTY_NOTICES* and COPYING* file at the repository's root. The presets/ folder's files go
// where what they configure is (docs/VERSIONS_PLAN.md, 3.4): setup.ini and verity-site.json in the web package,
// verity.ini.fragment in the server packages.
//
// What may be in a package is an allow-list (Packages()): a file that matches none of its patterns, or a required file
// that is missing, stops the packing. A deny-list stops it as well for anything that looks like game data, fonts,
// sound banks, the TDx library, databases, keys or debug files, wherever it is; the one kind of font file a package
// holds is the tools package's .eofont faces, and only the ones this run drew. Each package carries MANIFEST.txt (the
// SHA-256 and the path of every other file in it), and Verify() unpacks a package and checks all three. The archives
// are reproducible (Archive.h): entries sorted, one timestamp (SOURCE_DATE_EPOCH, else the last commit's time), no
// owner names, fixed permissions, gzip with no name or time.
#pragma once

#include "Archive.h"

#include "verity/tools/Process.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace verity::release {

namespace fs = std::filesystem;

// What stops a release: printed as "release: FAILED: <what>", exit 1.
class ReleaseError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline constexpr const char* kProject = "eo-verity";
inline constexpr const char* kManifest = "MANIFEST.txt";
inline constexpr const char* kSite0329k = "site-0.3.29k";

// Files a package requires from a version on: a package of an earlier version (1.0.0's, which Verify still checks)
// is complete without them.
struct Since {
    std::string version;
    std::vector<std::string> files;
};

struct Package {
    std::string key;                  // windows, linux, web or tools
    std::string name;                 // after eo-verity-VERSION-
    std::string archive;              // "zip" or "tar.gz"
    std::vector<std::string> allowed; // fnmatch patterns, relative to the package's top folder
    std::vector<std::string> required;
    std::vector<Since> requiredSince;

    // The required files of a package of `version` (nullopt: of every version).
    std::vector<std::string> RequiredFor(const std::optional<std::string>& version) const;
};

// The four packages, in the order they are packed.
const std::vector<Package>& Packages();
const Package& PackageOf(const std::string& key);

// The lists the packages are made of (tools/release's tests check the repository against them).
const std::vector<std::string>& ServerPresets();    // from 1.1.0
const std::vector<std::string>& ServerPresets1_2(); // from 1.2.0
const std::vector<std::string>& WebPresets();
const std::vector<std::string>& WebPresets1_2();
const std::vector<std::string>& WebSite();
const std::vector<std::string>& WebSite0329k();
const std::vector<std::string>& PageIcons();
const std::vector<std::string>& ToolsFiles();    // the tools packages' files but the programs and the faces
const std::vector<std::string>& ToolsSince1_1(); // and from 1.1.0
// The programs of the tools package for Windows (with ".exe") or Linux.
std::vector<std::string> ToolProgramFiles(bool windows);
const std::vector<std::string>& PresetVersions();

// Where a release reads from and builds into, under the repository's root.
struct Layout {
    explicit Layout(fs::path root);
    fs::path repo;
    fs::path windowsRoot;   // build/windows-clang-release, where the tools' programs are looked for
    fs::path windowsBuild;  // build/windows-clang-release/server
    fs::path webBuild;      // build/client-web-release-operator
    fs::path webBuild0329k; // build/client-web-release-operator-0.3.29k
    fs::path linuxBuild;    // out/release-linux-bin
    fs::path fontgen;       // build/client-native-release/verity_fontgen.exe
    fs::path freeFonts;     // out/release-fonts
    fs::path cache;         // out/release-cache
    fs::path presets;       // presets
};

// A version as numbers, for comparing: 1.10.0 is after 1.9.0.
std::vector<int> VersionKey(const std::string& version);

// fnmatch.fnmatchcase: `*` any run (a '/' included), `?` any one character, `[...]` and `[!...]` a set.
bool NameMatches(const std::string& name, const std::string& pattern);

// The repository's VERSION, which must be MAJOR.MINOR.PATCH.
std::string Version(const Layout& layout);
std::string PackageStem(const std::string& version, const Package& package);
std::string PackageFile(const std::string& version, const Package& package);

// Why `path` (relative, with '/') may not be in any package, or nullopt; `data`, when given, is read for keys.
std::optional<std::string> DeniedReason(const std::string& path, const std::string* data = nullptr);

// Every problem with a package's files: denied, not allowed, required and missing (`version`: the package's, for the
// files required from a version on; nullopt: all of them).
std::vector<std::string> CheckFiles(const Package& package, const Files& files,
                                    const std::optional<std::string>& version = std::nullopt);

// MANIFEST.txt for `files`: "SHA-256  path" for each file but the manifest, in path order.
std::string ManifestText(const Files& files);
std::vector<std::string> CheckManifest(const Files& files);

// Every .eofont in a package must be one this run drew, byte for byte.
std::vector<std::string> CheckFonts(const Files& files, const Files& drawn);

// The archives' one timestamp: SOURCE_DATE_EPOCH, else the last commit's time, else 1980-01-01.
std::int64_t SourceDate(const Layout& layout, const tools::Environment& env);

// The Linux programs at the package's top, which the tarball marks executable.
bool IsExecutable(const std::string& path);

void WriteArchive(const fs::path& target, const std::string& stem, const std::string& kind, const Files& files,
                  std::int64_t when);

// A package's files, relative to its top folder STEM. An entry outside it, a link or a device stops the reading.
Files ReadArchive(const fs::path& path, const std::string& stem);
void CheckEntry(const std::string& name, const std::string& stem);

// The problems with a package already made: its name, allow-list, deny-list, manifest, and VERSION, each as
// "<file name>: <problem>".
std::vector<std::string> Verify(const fs::path& path, const Package& package, const std::string& version);

// The package `path` is by its name.
const Package& PackageFor(const fs::path& path, const std::string& version);

// --- staging: what goes in each package, read from the builds and the repository -----------------------------------

Files CommonFiles(const Layout& layout, const std::string& version, const fs::path& quickstart);
bool ChangelogHas(const Layout& layout, const std::string& version);
// The presets' files of these names (presets/VERSION/NAME), those that exist.
Files PresetFiles(const Layout& layout, const std::vector<std::string>& names);
// `binaries`: {name in the package: built file}.
Files ServerFiles(const Layout& layout, const std::string& version, const std::map<std::string, fs::path>& binaries);
Files WebFiles(const Layout& layout, const std::string& version);
// One client's page from its operator build, as FOLDER/: checked to be that build of VERSION, of that client, and
// without test hooks.
Files SiteFiles(const std::string& version, const std::string& folder, const fs::path& build,
                const std::string& program, const std::string& client);
// `programs`: {name in the package: built file}; `licence`: the music bank's licence (MusicLicence); `fonts`: the
// faces this run drew.
Files ToolsPackageFiles(const Layout& layout, const std::string& version,
                        const std::map<std::string, fs::path>& programs, const Files& fonts,
                        const std::string& licence);

// Where each program is built, {file name: path}: in out/release-linux-bin for Linux, and for Windows the one file of
// that name under build/windows-clang-release. Throws ReleaseError naming every program that is not built.
std::map<std::string, fs::path> BuiltPrograms(const Layout& layout, bool windows,
                                              const std::vector<std::string>& names);

// The music bank's pins (client/tools/soundfont-pins.json, which the asset step reads too).
struct MusicPins {
    std::string name;
    std::string url;
    std::string sha256;
};
MusicPins LicencePins(const Layout& layout);

// The music bank's licence text at the pinned commit, kept in out/release-cache.
std::string MusicLicence(const Layout& layout);

// Packs `files` as package `key` into `out` after checking them (`drawn`: the faces this run drew), then verifies
// what it wrote. `say` gets the "packed ..." line.
fs::path Pack(const fs::path& out, const std::string& version, const std::string& key, Files files, std::int64_t when,
              const Files& drawn, const std::function<void(const std::string&)>& say);

// SHA256SUMS in `out`: "SHA-256  name" for each package, by name.
void WriteSums(const fs::path& out, std::vector<fs::path> targets);

struct Options {
    fs::path out; // empty: out/release
    bool noBuild = false;
    bool noLinux = false;
    std::vector<fs::path> verify;
    bool help = false;
};

// The command line; throws std::invalid_argument for one it does not take.
Options ParseOptions(const std::vector<std::string>& arguments);
std::string Usage();

// The whole release (or --verify), printing as it goes; returns the exit code.
int Release(const Options& options, const Layout& layout, const std::function<void(const std::string&)>& say);

} // namespace verity::release
