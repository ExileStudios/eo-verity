// verity-release: the release packages, what an operator downloads, made by one command from a clean tree
// (docs/OPERATING.md, "Releases"). It builds, then packs, into out/release/:
//   eo-verity-VERSION-server-windows-x64.zip   verity-server.exe, verity-dbtool.exe, verity-worldtool.exe (preset
//                                              windows-clang-release)
//   eo-verity-VERSION-server-linux-x64.tar.gz  verity-server, verity-dbtool, verity-worldtool
//   (server/docker/Dockerfile,
//                                              stage release-bin)
//   eo-verity-VERSION-web.zip                  the operator release of the page (verity-clientdev build web
//                                              --operator): site/ the 0.0.28 client's, site-0.3.29k/ the 0.3.29K
//                                              client's, each a whole page
//   eo-verity-VERSION-tools-windows-x64.zip    the world tool and the asset step (verity-worldtool, verity-assets,
//   eo-verity-VERSION-tools-linux-x64.tar.gz   verity-soundfont, verity-egfpatch), each built for its OS from the
//                                              same builds as the server packages, with the start-up lists, the
//                                              client's faces drawn from freely licensed fonts (Fonts.h) and the
//                                              migration guide
//   eo-verity-VERSION-client-windows-x86.zip   the desktop clients, verity_client and verity_client-0.3.29k, 32-bit
//   eo-verity-VERSION-client-linux-x86.tar.gz  x86 (verity-clientdev build native --desktop; Linux's in Docker,
//                                              client/docker), with the setup.ini to fill in and each version's
//                                              preset; no game data, fonts or music bank (the player's asset step)
//   eo-verity-VERSION-lxc-amd64.tar.xz         from 1.3.0, the LXC container template: a Debian 13 root file system
//                                              with systemd, the Linux package's server programs and the
//                                              verity-server unit (server/lxc/Dockerfile), both a Proxmox VE CT
//                                              template and an Incus image's root file system (docs/server/LXC.md)
//   eo-verity-VERSION-lxc-incus-metadata.tar.xz  that image's metadata.yaml, for `incus image import`
//   SHA256SUMS                                 the packages' SHA-256
// On macOS, `verity-release --macos` makes the macOS packages alone, into out/release-macos (the release workflow,
// .github/workflows/release-macos.yml, signs and notarizes their programs between the build and the packing):
//   eo-verity-VERSION-server-macos-arm64.tar.gz verity-server, verity-dbtool, verity-worldtool (preset
//                                              macos-clang-release), with the Linux tarball's files but Docker's
//   eo-verity-VERSION-tools-macos-arm64.tar.gz  the tools package's programs and files; its faces are drawn on Windows
//                                              (verity_fontgen, GDI), so they come from a folder of faces
//                                              (--faces-from: `verity-release fonts OUT --faces DIR` writes it from a
//                                              published Windows tools package's faces, each checked against
//                                              tools/release/faces.sha256) or a tools package (--fonts-from, checked
//                                              by --verify first); without either it is not made
//   eo-verity-VERSION-client-macos-arm64.tar.gz the desktop clients as 64-bit arm64 programs
//                                              (build/client-macos-desktop), with the client packages' other files;
//                                              each a bare Mach-O executable, as the server's are, that links only
//                                              macOS's own libraries (CheckMacosClient)
//   SHA256SUMS                                 the SHA-256 of the packages made
// A program that is not built (or has no CMake target yet) stops the release, named; nothing stands in for it.
// Each package also holds QUICKSTART.md (tools/release/), CHANGELOG.md, VERSION, its example configs, and every
// LICENSE*, NOTICE*, THIRD_PARTY_NOTICES* and COPYING* file at the repository's root. The presets/ folder's files go
// where what they configure is: setup.ini and verity-site.json in the web package, verity.ini.fragment in the server
// packages. From 1.3.0 the server and tools packages also hold the migration guide.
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
#include <string_view>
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
inline constexpr const char* kGuide = "MIGRATING_FROM_EOSERV.md";
inline constexpr const char* kSite0329k = "site-0.3.29k";

// Files a package requires from a version on: a package of an earlier version (1.0.0's, which Verify still checks)
// is complete without them.
struct Since {
    std::string version;
    std::vector<std::string> files;
};

struct Package {
    std::string key;                  // windows, linux, web, tools-windows, tools-linux, client-windows,
                                      // client-linux, lxc, lxc-incus, macos, tools-macos or client-macos
    std::string name;                 // after eo-verity-VERSION-
    std::string archive;              // "zip", "tar.gz" or "tar.xz"
    std::vector<std::string> allowed; // glob patterns (NameMatches), relative to the package's top folder
    std::vector<std::string> required;
    std::vector<Since> requiredSince;
    // An LXC root file system or an image's metadata: its entries sit at the archive's root, not under STEM/, and
    // links are allowed (devices, fifos and sockets are not).
    bool rootfs = false;

    // The required files of a package of `version` (nullopt: of every version).
    std::vector<std::string> RequiredFor(const std::optional<std::string>& version) const;
};

// The packages, in the order they are packed (the macOS ones last: a run on Windows makes the others).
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
const std::vector<std::string>& ToolsFiles(); // the tools packages' files but the programs and the faces
// The programs of the tools package for Windows (with ".exe") or Linux.
std::vector<std::string> ToolProgramFiles(bool windows);
// The programs of the client package for Windows (with ".exe"), or for Linux and macOS.
std::vector<std::string> ClientProgramFiles(bool windows);
// The system a desktop client package is for.
enum class ClientOs { Windows, Linux, Macos };
const std::vector<std::string>& PresetVersions();
// The Linux tarball's Compose stack from 1.3.0, {path in the package: file in server/docker/}, in package order.
const std::vector<std::pair<std::string, std::string>>& DockerLayout();

// The LXC template's EO Verity files: the Linux server package's, at their places in the container (the programs in
// usr/local/bin/, the rest in usr/share/verity/ with config/verity.example.ini as verity.example.ini, as in the
// Docker image), the verity-server unit, and usr/share/verity/MANIFEST.txt.
inline constexpr const char* kLxcShare = "usr/share/verity";
inline constexpr const char* kLxcUnit = "usr/lib/systemd/system/verity-server.service";
// The server package's path -> the container's.
std::string LxcPath(const std::string& packaged);
// The container's paths of EO Verity's files, the manifest among them.
const std::vector<std::string>& LxcFiles();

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
    fs::path dockerSource;  // server/docker
    fs::path lxcSource;     // server/lxc
    fs::path lxcWork;       // out/release-lxc: the staged files (payload/) and the built rootfs.tar (rootfs/)
    fs::path presets;       // presets
    fs::path desktopBuild;  // build/client-native-release-desktop-both, the Windows desktop clients
    fs::path linuxClient;   // out/release-linux-client-bin, the Linux desktop clients (client/docker)
    fs::path macosRoot;     // build/macos-clang-release, where the macOS programs are looked for
    fs::path macosBuild;    // build/macos-clang-release/server
    fs::path macosClient;   // build/client-macos-desktop, the macOS desktop clients
};

// A version as numbers, for comparing: 1.10.0 is after 1.9.0.
std::vector<int> VersionKey(const std::string& version);

// A glob match, with case: `*` any run (a '/' included), `?` any one character, `[...]` and `[!...]` a set.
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

// The DLLs a Windows program imports (its import and delay-load tables), from the program's bytes. Throws
// ReleaseError when the bytes are not a 32- or 64-bit PE image or a table points outside the file.
std::vector<std::string> ImportedDlls(std::string_view image);
// Whether `dll` is the Visual C++ runtime, which a player would have to install: MSVCP*, VCRUNTIME* and
// api-ms-win-crt-* (the Universal CRT), in any case.
bool IsRuntimeDll(std::string_view dll);
// Each Windows desktop client program among `files` that imports the Visual C++ runtime, as "<program>: imports
// <DLLs>": the client carries its runtime inside it (the static CRT), so a player installs nothing.
std::vector<std::string> CheckClientImports(const Files& files);

// What a macOS program is, from its bytes: a thin 64-bit Mach-O's CPU, file type and the libraries it links (its
// LC_LOAD_DYLIB, LC_LOAD_WEAK_DYLIB, LC_REEXPORT_DYLIB, LC_LAZY_LOAD_DYLIB and LC_LOAD_UPWARD_DYLIB commands, in
// order). Throws ReleaseError when the bytes are not a thin 64-bit Mach-O (a universal one included) or a load
// command runs past the end.
struct MachO {
    std::uint32_t cpuType = 0;  // CPU_TYPE_ARM64 is 0x0100000C
    std::uint32_t fileType = 0; // MH_EXECUTE is 2
    std::vector<std::string> dylibs;
};
MachO ReadMachO(std::string_view image);
// Whether `dylib` is part of macOS itself, on every Mac: under /usr/lib/ or /System/Library/.
bool IsSystemLibrary(std::string_view dylib);
// Each macOS desktop client program among `files` that is not an arm64 executable, or links a library macOS does not
// have (Homebrew's, a build folder's, an @rpath one), as "<program>: <why>": the client carries SDL and its C++ code
// inside it, so a player installs nothing.
std::vector<std::string> CheckMacosClient(const Files& files);

void WriteArchive(const fs::path& target, const std::string& stem, const std::string& kind, const Files& files,
                  std::int64_t when);

// A package's files, relative to its top folder STEM. An entry outside it, a link or a device stops the reading.
Files ReadArchive(const fs::path& path, const std::string& stem);
void CheckEntry(const std::string& name, const std::string& stem);

// The problems with a package already made: its name, allow-list, deny-list, manifest, and VERSION, each as
// "<file name>: <problem>".
std::vector<std::string> Verify(const fs::path& path, const Package& package, const std::string& version);

// An LXC root file system read back from its tar: the files' bytes, and every entry (folders and links too) by its
// path without "./", with its owner, permissions and link target. An entry outside the root (absolute, or with
// ".."), a device, a fifo or a socket stops the reading.
struct Rootfs {
    Files files;
    std::map<std::string, Entry> entries; // without the files' bytes
};
Rootfs ReadRootfs(std::string_view tar);

// The LXC template's own checks, beyond the allow-list and the deny-list: systemd as /sbin/init, Debian's
// os-release, the unit enabled, the programs root's and executable, /srv/eo the server user's, nothing in /dev,
// /proc, /sys, /run or /tmp, no machine-id and no ssh host key, and EO Verity's files as usr/share/verity/MANIFEST.txt
// lists them, of `version`.
std::vector<std::string> CheckLxc(const Rootfs& rootfs, const std::string& version);

// The Incus image's metadata for the template of `version` made at `when`: metadata.yaml and templates/hostname.tpl.
Files IncusMetadata(const std::string& version, std::int64_t when);
std::vector<std::string> CheckIncusMetadata(const Files& files, const std::string& version);

// The package `path` is by its name.
const Package& PackageFor(const fs::path& path, const std::string& version);

// --- staging: what goes in each package, read from the builds and the repository -----------------------------------

Files CommonFiles(const Layout& layout, const std::string& version, const fs::path& quickstart);
bool ChangelogHas(const Layout& layout, const std::string& version);
// The presets' files of these names (presets/VERSION/NAME), those that exist.
Files PresetFiles(const Layout& layout, const std::vector<std::string>& names);
// `binaries`: {name in the package: built file}; `docker`: the Linux tarball, with the Compose stack from 1.3.0.
Files ServerFiles(const Layout& layout, const std::string& version, const std::map<std::string, fs::path>& binaries,
                  bool docker = false);
Files WebFiles(const Layout& layout, const std::string& version);
// One client's page from its operator build, as FOLDER/: checked to be that build of VERSION, of that client, and
// without test hooks.
Files SiteFiles(const std::string& version, const std::string& folder, const fs::path& build,
                const std::string& program, const std::string& client);
// The LXC template's EO Verity files (LxcPath of the Linux server package's, the unit, the manifest); `binaries`:
// {name in the package: built file}.
Files LxcPayload(const Layout& layout, const std::string& version, const std::map<std::string, fs::path>& binaries);

// `programs`: {name in the package: built file}; `licence`: the music bank's licence (MusicLicence); `fonts`: the
// faces this run drew.
Files ToolsPackageFiles(const Layout& layout, const std::string& version,
                        const std::map<std::string, fs::path>& programs, const Files& fonts,
                        const std::string& licence);

// A desktop client package's files for `os`; `programs`: {name: built file}.
Files ClientFiles(const Layout& layout, const std::string& version, ClientOs os,
                  const std::map<std::string, fs::path>& programs);
// The desktop clients as built: build/client-native-release-desktop-both on Windows, out/release-linux-client-bin/bin
// for Linux, build/client-macos-desktop for macOS. Throws ReleaseError naming every one that is not built.
std::map<std::string, fs::path> ClientBuilt(const Layout& layout, ClientOs os);

// Where each program is built, {file name: path}: in out/release-linux-bin for Linux, and for Windows the one file of
// that name under build/windows-clang-release. Throws ReleaseError naming every program that is not built.
std::map<std::string, fs::path> BuiltPrograms(const Layout& layout, bool windows,
                                              const std::vector<std::string>& names);
// The one file of each name under `root` (CMakeFiles and vcpkg_installed left out); throws ReleaseError naming every
// program that is not built, or is built more than once.
std::map<std::string, fs::path> BuiltProgramsUnder(const fs::path& root, const std::vector<std::string>& names);

// The faces of a tools package made by a release on Windows (fonts/: the .eofont files, their licences, README and
// source), after --verify's checks of that package as the version its name gives.
Files FacesFrom(const fs::path& package);
// The faces in a folder `verity-release fonts OUT` wrote (in the macOS job, with --faces), as the tools package's
// fonts/; throws ReleaseError for a missing folder or one without a face. Pack then checks them as it checks faces
// drawn in the run.
Files FacesIn(const fs::path& folder);
// How many faces (fonts/NAME.eofont, not under source/) `files` holds.
std::size_t FaceCount(const Files& files);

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

// The LXC template and its Incus metadata into `out`: stages LxcPayload in out/release-lxc/payload, builds the root
// file system in Docker (server/lxc/Dockerfile), checks it as Verify does, compresses it, and verifies both packages.
std::vector<fs::path> PackLxc(const Layout& layout, const fs::path& out, const std::string& version,
                              const std::map<std::string, fs::path>& binaries, std::int64_t when,
                              const std::function<void(const std::string&)>& say);

// SHA256SUMS in `out`: "SHA-256  name" for each package, by name.
void WriteSums(const fs::path& out, std::vector<fs::path> targets);

struct Options {
    fs::path out; // empty: out/release
    bool noBuild = false;
    bool noLinux = false;
    bool lxcOnly = false; // `verity-release lxc`: the LXC template alone, from the Linux programs
    bool macos = false;   // the macOS packages alone (on macOS)
    fs::path fontsFrom;   // with --macos: the tools package whose faces the macOS tools package takes
    fs::path facesFrom;   // with --macos: the folder of faces (verity-release fonts OUT) it takes instead
    std::vector<fs::path> verify;
    bool help = false;
};

// The command line; throws std::invalid_argument for one it does not take.
Options ParseOptions(const std::vector<std::string>& arguments);
std::string Usage();

// The whole release (or --verify), printing as it goes; returns the exit code.
int Release(const Options& options, const Layout& layout, const std::function<void(const std::string&)>& say);

} // namespace verity::release
