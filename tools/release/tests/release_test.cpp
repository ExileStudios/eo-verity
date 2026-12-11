// verity-release: the packages' allow-list, deny-list and manifest, the archives' reproducibility, and the one
// version. Each package test packs a small stand-in package into a scratch folder, unpacks it again (Verify) and
// checks what came out; the packages verity-release last made (out/release/) are verified the same way.
#include "Release.h"

#include "tar_items.h"
#include "test_folder.h"

#include "verity/tools/Fingerprint.h"
#include "verity/tools/Json.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <optional>
#include <set>
#include <sstream>

namespace verity::release {
namespace {

using tools::test::Folder;
using Problems = std::vector<std::string>;

const std::string& Ver()
{
    static const std::string ver = "1.2.3";
    return ver;
}

constexpr std::int64_t kWhen = 1'700'000'000;

const fs::path& Repo()
{
    static const fs::path repo = fs::path(reinterpret_cast<const char8_t*>(VERITY_SOURCE_ROOT));
    return repo;
}

Files Common()
{
    return {{"QUICKSTART.md", "# start\n"},
            {"CHANGELOG.md", "## 1.2.3\n"},
            {"VERSION", Ver() + "\n"},
            {"LICENSE", "licence text\n"},
            {"THIRD_PARTY_NOTICES.md", "# notices\n"}};
}

Files Server(const std::vector<std::string>& binaries, bool docker = false)
{
    Files files = Common();
    files["config/verity.example.ini"] = "[server]\n";
    files["sql/schema.sqlite.sql"] = "CREATE TABLE a(b);\n";
    files["sql/schema.mysql.sql"] = "CREATE TABLE a(b INT);\n";
    for (const std::string& name : binaries) {
        files[name] = "\x7f"
                      "ELF binary " +
                      name;
    }
    for (const auto* list : {&ServerPresets(), &ServerPresets1_2()}) {
        for (const std::string& path : *list) {
            files[path] = "; " + path + "\n";
        }
    }
    files[kGuide] = "# guide\n";
    if (docker) {
        for (const auto& entry : DockerLayout()) {
            files[entry.first] = "# " + entry.first + "\n";
        }
    }
    return files;
}

Files Web()
{
    Files files = Common();
    files["examples/setup.ini"] = "[CONNECTION]\nHost=eo.example.org\nPort=443\n";
    std::vector<std::string> paths = WebSite();
    paths.push_back("site/verity-present.js");
    for (const auto* list : {&WebPresets(), &WebPresets1_2(), &WebSite0329k()}) {
        paths.insert(paths.end(), list->begin(), list->end());
    }
    paths.push_back(std::string(kSite0329k) + "/verity-present.js");
    for (const std::string& path : paths) {
        files[path] = "// " + path + "\n";
    }
    return files;
}

Files DrawnFonts()
{
    return {{"fonts/MS_Sans_Serif-8.eofont", "EOFN sans 8"}, {"fonts/Arial-7.eofont", "EOFN arial 7"}};
}

Files Tools(bool windows)
{
    Files files = Common();
    for (const std::string& path : ToolsFiles()) {
        files[path] = "# " + path + "\n";
    }
    for (const std::string& program : ToolProgramFiles(windows)) {
        files[program] = (windows ? "MZ "
                                  : "\x7f"
                                    "ELF ") +
                         program;
    }
    for (const auto& [path, data] : DrawnFonts()) {
        files[path] = data;
    }
    return files;
}

// A Windows program's bytes as far as its imports go: the MZ and PE headers, one section and in it the import table
// (`imports`) and the delay-load table (`delayed`), each DLL's name after them. `wide`: a 64-bit (PE32+) image.
std::string PeImage(const std::vector<std::string>& imports, const std::vector<std::string>& delayed = {},
                    bool wide = false)
{
    std::string image(0x400, '\0');
    const auto put = [&](std::size_t at, std::uint32_t value, std::size_t size) {
        if (image.size() < at + size) {
            image.resize(at + size, '\0');
        }
        for (std::size_t i = 0; i < size; ++i) {
            image[at + i] = static_cast<char>((value >> (8U * i)) & 0xFFU);
        }
    };
    constexpr std::size_t kPe = 0x40;
    constexpr std::size_t kOptional = kPe + 24;
    constexpr std::uint32_t kSectionFile = 0x400;
    constexpr std::uint32_t kSectionAddress = 0x1000;
    constexpr std::size_t kDirectory = 8; // a data directory: RVA and size
    const std::size_t directories = kOptional + (wide ? 112U : 96U);
    const std::size_t optionalSize = directories - kOptional + (16 * kDirectory);
    put(0, 0x5A4D, 2);
    put(0x3C, kPe, 4);
    put(kPe, 0x00004550, 4);
    put(kPe + 4, wide ? 0x8664U : 0x14CU, 2);
    put(kPe + 6, 1, 2);
    put(kPe + 20, static_cast<std::uint32_t>(optionalSize), 2);
    put(kOptional, wide ? 0x20BU : 0x10BU, 2);
    put(directories - 4, 16, 4);
    const auto importsAt = static_cast<std::uint32_t>(0);
    const auto delayedAt = static_cast<std::uint32_t>((imports.size() + 1) * 20);
    auto nameAt = static_cast<std::uint32_t>(delayedAt + ((delayed.size() + 1) * 32));
    std::string data(nameAt, '\0');
    const auto table = [&](const std::vector<std::string>& dlls, std::uint32_t at, std::size_t entrySize,
                           std::size_t field) {
        for (std::size_t i = 0; i < dlls.size(); ++i) {
            const std::uint32_t rva = kSectionAddress + nameAt;
            for (std::size_t b = 0; b < 4; ++b) {
                data[at + (i * entrySize) + field + b] = static_cast<char>((rva >> (8U * b)) & 0xFFU);
            }
            data.append(dlls[i]).push_back('\0');
            nameAt = static_cast<std::uint32_t>(data.size());
        }
    };
    table(imports, importsAt, 20, 12);
    table(delayed, delayedAt, 32, 4);
    if (!imports.empty()) {
        put(directories + 8, kSectionAddress + importsAt, 4);
    }
    if (!delayed.empty()) {
        put(directories + (13 * kDirectory), kSectionAddress + delayedAt, 4);
    }
    const std::size_t section = kOptional + optionalSize;
    image.replace(section, 8, ".idata\0\0", 8);
    put(section + 8, static_cast<std::uint32_t>(data.size()), 4);
    put(section + 12, kSectionAddress, 4);
    put(section + 16, static_cast<std::uint32_t>(data.size()), 4);
    put(section + 20, kSectionFile, 4);
    image.resize(kSectionFile);
    image += data;
    return image;
}

constexpr std::uint32_t kCpuArm64 = 0x0100000CU;
constexpr std::uint32_t kCpuX86_64 = 0x01000007U;
constexpr std::uint32_t kExecute = 2;
constexpr std::uint32_t kDylib = 6;

// A 64-bit Mach-O image with these load commands: each library as an LC_LOAD_DYLIB, then an LC_LOAD_WEAK_DYLIB for
// each weak one, and nothing else of a program.
std::string MachOImage(const std::vector<std::string>& dylibs, std::uint32_t cpu = kCpuArm64,
                       std::uint32_t type = kExecute, const std::vector<std::string>& weak = {})
{
    const auto put = [](std::string& out, std::uint32_t value) {
        for (std::size_t b = 0; b < 4; ++b) {
            out.push_back(static_cast<char>((value >> (8U * b)) & 0xFFU));
        }
    };
    std::string commands;
    std::uint32_t count = 0;
    const auto add = [&](std::uint32_t command, const std::string& name) {
        const std::size_t size = (24 + name.size() + 1 + 7) / 8 * 8; // dylib_command, the name, padded to 8
        put(commands, command);
        put(commands, static_cast<std::uint32_t>(size));
        put(commands, 24); // the name's offset
        put(commands, 2);  // timestamp
        put(commands, 0x10000U);
        put(commands, 0x10000U);
        commands += name;
        commands.append(size - 24 - name.size(), '\0');
        ++count;
    };
    for (const std::string& name : dylibs) {
        add(0xCU, name);
    }
    for (const std::string& name : weak) {
        add(0x80000018U, name);
    }
    std::string image;
    put(image, 0xFEEDFACFU);
    put(image, cpu);
    put(image, 0);
    put(image, type);
    put(image, count);
    put(image, static_cast<std::uint32_t>(commands.size()));
    put(image, 0);
    put(image, 0);
    return image + commands + "__TEXT";
}

const std::vector<std::string>& SystemDylibs()
{
    static const std::vector<std::string> dylibs = {"/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa",
                                                    "/usr/lib/libc++.1.dylib", "/usr/lib/libSystem.B.dylib"};
    return dylibs;
}

Files Client(ClientOs os)
{
    Files files = Common();
    files["examples/setup.ini"] = "[CONNECTION]\nHost=eo.example.org\nPort=8078\n";
    files["presets/0.3.29k/setup.ini"] = "[CONNECTION]\n";
    files["presets/0.3.29k/README.txt"] = "presets\n";
    for (const std::string& program : ClientProgramFiles(os == ClientOs::Windows)) {
        files[program] = os == ClientOs::Windows ? PeImage({"KERNEL32.dll", "USER32.dll"}) + program
                         : os == ClientOs::Macos ? MachOImage(SystemDylibs()) + program
                                                 : "\x7f"
                                                   "ELF " +
                                                       program;
    }
    if (os == ClientOs::Linux) {
        files["verity-client.desktop"] = "[Desktop Entry]\n";
        files["verity-client.png"] = "\x89PNG";
    }
    return files;
}

Files StandIn(const std::string& key)
{
    if (key == "windows") {
        return Server({"verity-server.exe", "verity-dbtool.exe", "verity-worldtool.exe"});
    }
    if (key == "linux") {
        return Server({"verity-server", "verity-dbtool", "verity-worldtool"}, true);
    }
    if (key == "web") {
        return Web();
    }
    if (key == "client-windows") {
        return Client(ClientOs::Windows);
    }
    if (key == "client-linux") {
        return Client(ClientOs::Linux);
    }
    if (key == "client-macos") {
        return Client(ClientOs::Macos);
    }
    return Tools(key == "tools-windows");
}

const std::vector<std::string>& Keys()
{
    static const std::vector<std::string> keys = {"windows",     "linux",          "web",          "tools-windows",
                                                  "tools-linux", "client-windows", "client-linux", "client-macos"};
    return keys;
}

// CheckFiles on a package's files as packed (Pack adds the manifest).
Problems Checked(const Package& package, Files files, const std::string& version)
{
    files[kManifest] = "";
    return CheckFiles(package, files, version);
}

Files Without(const Files& files, const std::function<bool(const std::string&)>& drop)
{
    Files out;
    for (const auto& [path, data] : files) {
        if (!drop(path)) {
            out[path] = data;
        }
    }
    return out;
}

Files WithoutPresets(const Files& files)
{
    return Without(files, [](const std::string& path) { return path.starts_with("presets/"); });
}

// A package's stand-in files as a 1.0.0 package had them: without presets/ and the 0.3.29K page.
Files As100(const Files& files)
{
    return Without(WithoutPresets(files),
                   [](const std::string& path) { return path.starts_with(std::string(kSite0329k) + "/"); });
}

Files Merged(Files files, const Files& more)
{
    for (const auto& [path, data] : more) {
        files[path] = data;
    }
    return files;
}

Problems MissingAll(const std::vector<std::string>& paths)
{
    Problems out;
    for (const std::string& path : paths) {
        out.push_back(path + ": required and missing");
    }
    return out;
}

Problems Sorted(Problems problems)
{
    std::sort(problems.begin(), problems.end());
    return problems;
}

bool Contains(const Problems& problems, const std::string& problem)
{
    return std::find(problems.begin(), problems.end(), problem) != problems.end();
}

std::string ReleaseErrorOf(const std::function<void()>& run)
{
    try {
        run();
    } catch (const ReleaseError& e) {
        return e.what();
    }
    ADD_FAILURE() << "no ReleaseError";
    return {};
}

fs::path PackInto(const Folder& folder, const std::string& key, const Files& files, const std::string& version = Ver())
{
    return Pack(folder.path(), version, key, files, kWhen, DrawnFonts(), nullptr);
}

std::vector<std::string> Packed(const fs::path& out)
{
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(out)) {
        const std::string name = tools::AsUtf8(entry.path().filename().string());
        if (name.starts_with("eo-verity-")) {
            names.push_back(name);
        }
    }
    return names;
}

TEST(ReleasePack, EachPackageUnpacksToItsManifest)
{
    Folder folder;
    for (const std::string& key : Keys()) {
        SCOPED_TRACE(key);
        const Files files = StandIn(key);
        const Package& package = PackageOf(key);
        const fs::path target = PackInto(folder, key, files);
        EXPECT_EQ(tools::AsUtf8(target.filename().string()),
                  "eo-verity-" + Ver() + "-" + package.name + "." + package.archive);
        EXPECT_EQ(Verify(target, package, Ver()), Problems{});
        const Files got = ReadArchive(target, PackageStem(Ver(), package));
        EXPECT_EQ(got.size(), files.size() + 1);
        std::map<std::string, std::string> listed;
        for (const std::string& line : tools::SplitLines(got.at(kManifest))) {
            listed[line.substr(line.find("  ") + 2)] = line.substr(0, line.find("  "));
        }
        EXPECT_EQ(listed.size(), files.size());
        for (const auto& [path, data] : files) {
            EXPECT_EQ(got.at(path), data) << path;
            EXPECT_EQ(listed[path], tools::Sha256Hex(data)) << path;
        }
    }
}

TEST(ReleasePack, TheSameFilesMakeTheSameBytes)
{
    Folder first;
    Folder second;
    for (const std::string& key : Keys()) {
        SCOPED_TRACE(key);
        const std::string a = tools::ReadFile(PackInto(first, key, StandIn(key)));
        const std::string b = tools::ReadFile(PackInto(second, key, StandIn(key)));
        EXPECT_EQ(tools::Sha256Hex(a), tools::Sha256Hex(b));
    }
}

TEST(ReleasePack, TheLinuxBinariesAreExecutableAndOwnedByNobody)
{
    Folder folder;
    const fs::path target = PackInto(folder, "linux", StandIn("linux"));
    const std::string bytes = tools::ReadFile(target);
    EXPECT_EQ(bytes.substr(4, 4), std::string(4, '\0')); // gzip without a time
    const std::string tar = Gunzip(bytes);
    std::map<std::string, std::string> modes;
    for (std::size_t at = 0; at + 512 <= tar.size(); at += 512) {
        const std::string block = tar.substr(at, 512);
        if (block.find_first_not_of('\0') == std::string::npos) {
            break;
        }
        const std::string name = block.substr(0, block.find('\0'));
        EXPECT_EQ(block.substr(108, 16), std::string("0000000\0"
                                                     "0000000\0",
                                                     16))
            << name;                                                     // uid, gid 0
        EXPECT_EQ(block.substr(265, 64), std::string(64, '\0')) << name; // no owner names
        EXPECT_EQ(std::stoll(block.substr(136, 11), nullptr, 8), kWhen) << name;
        const auto size = static_cast<std::size_t>(std::stoull(block.substr(124, 11), nullptr, 8));
        if (block[156] == '0') {
            modes[name.substr(name.find('/') + 1)] = block.substr(100, 7);
        }
        at += (size + 511) / 512 * 512;
    }
    EXPECT_EQ(modes.at("verity-server"), "0000755");
    EXPECT_EQ(modes.at("VERSION"), "0000644");
}

TEST(ReleasePack, DeniedFilesStopThePacking)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"gm.dls", "bank"},
        {"site/gm.dls.sf2", "bank"},
        {"site/assets/gfx/gfx001.egf", "data"},
        {"site/verity-fonts.ttf", "font"},
        {"maps/00001.emf", "map"},
        {"pub/dat001.eif", "pub"},
        {"sfx/sfx001.wav", "sound"},
        {"jbox/jbox001.mid", "music"},
        {"TDx/TDxCore.dll", "library"},
        {"tdx-runtime.dll", "library"},
        {"config/verity.ini", "[database]\npassword = x\n"},
        {"data/endless_db.sqlite", "db"},
        {"verity-server.pdb", "debug"},
        {"notes.txt", "-----BEGIN RSA PRIVATE KEY-----\n"},
    };
    Folder folder;
    for (const auto& [path, data] : cases) {
        SCOPED_TRACE(path);
        Files files = StandIn("web");
        files[path] = data;
        EXPECT_NE(ReleaseErrorOf([&] { PackInto(folder, "web", files); }).find(path + ": denied"), std::string::npos);
        EXPECT_TRUE(Packed(folder.path()).empty());
    }
}

TEST(ReleasePack, OnlyTheFontsThisRunDrewArePacked)
{
    Folder folder;
    Files files = StandIn("tools-windows");
    files["fonts/Arial-9.eofont"] = "EOFN drawn from some other font";
    EXPECT_NE(ReleaseErrorOf([&] {
                  PackInto(folder, "tools-windows", files);
              }).find("fonts/Arial-9.eofont: a font this run did not draw from the free fonts"),
              std::string::npos);
    files = StandIn("tools-windows");
    files["fonts/Arial-7.eofont"] = "EOFN changed";
    EXPECT_FALSE(ReleaseErrorOf([&] { PackInto(folder, "tools-windows", files); }).empty());
    files = StandIn("web");
    files["site/fonts/MS_Sans_Serif-8.eofont"] = "EOFN sans 8";
    EXPECT_NE(ReleaseErrorOf([&] {
                  PackInto(folder, "web", files);
              }).find("site/fonts/MS_Sans_Serif-8.eofont: not on the web allow-list"),
              std::string::npos);
}

TEST(ReleasePack, FilesOffTheAllowListStopThePacking)
{
    Folder folder;
    Files files = StandIn("windows");
    files["probe.wasm"] = std::string("\0asm", 4);
    EXPECT_NE(ReleaseErrorOf([&] {
                  PackInto(folder, "windows", files);
              }).find("probe.wasm: not on the server-windows-x64 allow-list"),
              std::string::npos);
}

TEST(ReleasePack, MissingRequiredFilesStopThePacking)
{
    Folder folder;
    Files files = StandIn("web");
    files.erase("site/verity_client.wasm");
    EXPECT_NE(
        ReleaseErrorOf([&] { PackInto(folder, "web", files); }).find("site/verity_client.wasm: required and missing"),
        std::string::npos);
    for (const std::string notice : {"LICENSE", "THIRD_PARTY_NOTICES.md"}) {
        for (const std::string& key : Keys()) {
            std::string trace = key;
            trace.append(" ").append(notice);
            SCOPED_TRACE(trace);
            files = StandIn(key);
            files.erase(notice);
            EXPECT_NE(ReleaseErrorOf([&] { PackInto(folder, key, files); }).find(notice + ": required and missing"),
                      std::string::npos);
        }
    }
}

TEST(ReleasePack, VerifyFindsAChangedOrAddedFile)
{
    Folder folder;
    const fs::path target = PackInto(folder, "web", StandIn("web"));
    const std::string stem = PackageStem(Ver(), PackageOf("web"));
    Files copy;
    for (const Entry& entry : ReadZip(tools::ReadFile(target))) {
        copy[entry.name.substr(stem.size() + 1)] =
            entry.name.ends_with("index.html") ? entry.data + "changed" : entry.data;
    }
    copy["site/extra.js"] = "// not listed\n";
    fs::create_directories(folder.path() / "tampered");
    const fs::path tampered = folder.path() / "tampered" / target.filename();
    tools::WriteFile(tampered, WriteZip(stem, copy, kWhen));
    const Problems problems = Verify(tampered, PackageOf("web"), Ver());
    const std::string name = tools::AsUtf8(target.filename().string());
    EXPECT_TRUE(Contains(problems, name + ": site/index.html: its SHA-256 differs from MANIFEST.txt"));
    EXPECT_TRUE(Contains(problems, name + ": site/extra.js: not on the web allow-list"));
    EXPECT_TRUE(Contains(problems, name + ": site/extra.js: in the package, not in MANIFEST.txt"));
}

TEST(ReleasePack, VerifyRefusesEntriesOutsideThePackageFolder)
{
    Folder folder;
    const fs::path target = folder.path() / ("eo-verity-" + Ver() + "-web.zip");
    tools::WriteFile(target, WriteZip("..", {{"escape.txt", "x"}}, kWhen));
    EXPECT_FALSE(ReleaseErrorOf([&] { Verify(target, PackageOf("web"), Ver()); }).empty());
    EXPECT_FALSE(ReleaseErrorOf([&] { CheckEntry("/eo-verity/x", "eo-verity"); }).empty());
    EXPECT_FALSE(ReleaseErrorOf([&] { CheckEntry("eo-verity/../x", "eo-verity"); }).empty());
    EXPECT_FALSE(ReleaseErrorOf([&] { CheckEntry("other/x", "eo-verity"); }).empty());
    CheckEntry("./eo-verity//x", "eo-verity");
}

TEST(ReleasePack, NamesMatchAsGlobPatterns)
{
    EXPECT_TRUE(NameMatches("site/verity-a.js", "site/verity-*.js"));
    EXPECT_TRUE(NameMatches("site/verity-a/b.js", "site/verity-*.js")); // '*' crosses '/'
    EXPECT_FALSE(NameMatches("Site/verity-a.js", "site/verity-*.js"));
    EXPECT_TRUE(NameMatches("ab", "a?"));
    EXPECT_TRUE(NameMatches("a1", "a[0-9]"));
    EXPECT_FALSE(NameMatches("a1", "a[!0-9]"));
    EXPECT_TRUE(NameMatches("a]", "a[]]"));
    EXPECT_TRUE(NameMatches("a[", "a["));
    EXPECT_TRUE(NameMatches("x.sqlite-wal", "*.sqlite-*"));
    EXPECT_TRUE(NameMatches("", "*"));
    EXPECT_FALSE(NameMatches("", "?"));
}

TEST(ReleasePresets, SiteFilesGoInTheWebPackageAndServerFilesInTheServerPackages)
{
    const Layout layout(Repo());
    const Files site = PresetFiles(layout, {"setup.ini", "verity-site.json"});
    std::vector<std::string> expected = WebPresets();
    expected.insert(expected.end(), WebPresets1_2().begin(), WebPresets1_2().end());
    std::sort(expected.begin(), expected.end());
    std::vector<std::string> got;
    for (const auto& [path, data] : site) {
        got.push_back(path);
        EXPECT_EQ(data, tools::ReadFile(Repo() / path));
    }
    EXPECT_EQ(got, expected);
    const Package web = PackageOf("web");
    const Package windows = PackageOf("windows");
    EXPECT_EQ(Checked(web, Merged(WithoutPresets(Web()), site), Ver()), Problems{});
    const Files fragment = PresetFiles(layout, {"verity.ini.fragment", "README.txt"});
    std::vector<std::string> serverPresets = ServerPresets();
    serverPresets.insert(serverPresets.end(), ServerPresets1_2().begin(), ServerPresets1_2().end());
    got.clear();
    for (const auto& entry : fragment) {
        got.push_back(entry.first);
    }
    std::vector<std::string> sortedServer = serverPresets;
    std::sort(sortedServer.begin(), sortedServer.end());
    EXPECT_EQ(got, sortedServer);
    const Files serverFiles = WithoutPresets(Server({"verity-server.exe", "verity-dbtool.exe"}));
    EXPECT_EQ(Checked(windows, Merged(serverFiles, fragment), Ver()), Problems{});
    EXPECT_EQ(Checked(windows, serverFiles, Ver()), MissingAll(serverPresets));
    EXPECT_TRUE(Contains(Checked(web, Merged(Web(), fragment), Ver()),
                         "presets/0.3.29k/verity.ini.fragment: not on the web allow-list"));
    EXPECT_TRUE(Contains(Checked(windows, Merged(serverFiles, site), Ver()),
                         "presets/0.0.28/setup.ini: not on the server-windows-x64 allow-list"));
}

TEST(ReleasePresets, BothServerPackagesShipEachPresetsReadmeFrom110)
{
    const Layout layout(Repo());
    std::set<std::string> readmes;
    for (const std::string& v : PresetVersions()) {
        EXPECT_TRUE(fs::is_regular_file(Repo() / "presets" / v / "README.txt")) << v;
        readmes.insert("presets/" + v + "/README.txt");
    }
    const Files packed = ServerFiles(layout, Ver(), {});
    for (const std::string& path : readmes) {
        ASSERT_TRUE(packed.contains(path)) << path;
        EXPECT_EQ(packed.at(path), tools::ReadFile(Repo() / path));
    }
    for (const auto& [key, binaries] : std::vector<std::pair<std::string, std::vector<std::string>>>{
             {"windows", {"verity-server.exe", "verity-dbtool.exe"}}, {"linux", {"verity-server", "verity-dbtool"}}}) {
        SCOPED_TRACE(key);
        const Package& package = PackageOf(key);
        const Files files = Server(binaries);
        EXPECT_EQ(Checked(package, files, "1.1.0"), Problems{});
        const Files without = Without(files, [&](const std::string& path) { return readmes.contains(path); });
        Problems missing;
        for (const std::string& path : readmes) {
            if (std::find(ServerPresets1_2().begin(), ServerPresets1_2().end(), path) == ServerPresets1_2().end()) {
                missing.push_back(path + ": required and missing");
            }
        }
        EXPECT_EQ(Sorted(Checked(package, without, "1.1.0")), Sorted(missing));
        EXPECT_EQ(Checked(package, As100(files), "1.0.0"), Problems{});
    }
}

TEST(ReleasePresets, EveryFileAPresetsReadmeNamesIsInTheFolderAndThePackageItNames)
{
    // "What is here": each "<file>   Server package." or "<file>   Web package." line. The web package carries each
    // README too, so a file its README places in the server packages is not in the web one by design.
    const std::map<std::string, std::vector<std::string>> shippedBy = {{"Server", {"windows", "linux"}},
                                                                       {"Web", {"web"}}};
    for (const std::string& v : PresetVersions()) {
        SCOPED_TRACE(v);
        const fs::path folder = Repo() / "presets" / v;
        std::map<std::string, std::string> named;
        for (const std::string& line : tools::SplitLines(tools::ReadFile(folder / "README.txt"))) {
            std::istringstream in(line);
            std::vector<std::string> words;
            for (std::string word; in >> word;) {
                words.push_back(word);
            }
            if (line.starts_with("  ") && words.size() >= 3 && words[0].find('.') != std::string::npos &&
                shippedBy.contains(words[1]) && words[2].starts_with("package")) {
                named[words[0]] = words[1];
            }
        }
        EXPECT_FALSE(named.empty()) << "no files named under What is here";
        std::vector<std::string> onDisk;
        for (const auto& entry : fs::directory_iterator(folder)) {
            const std::string name = tools::AsUtf8(entry.path().filename().string());
            if (name != "README.txt") {
                onDisk.push_back(name);
            }
        }
        std::sort(onDisk.begin(), onDisk.end());
        std::vector<std::string> names;
        names.reserve(named.size());
        for (const auto& entry : named) {
            names.push_back(entry.first);
        }
        EXPECT_EQ(names, onDisk);
        for (const auto& [name, where] : named) {
            std::string path = "presets/";
            path.append(v).append("/").append(name);
            for (const std::string& key : shippedBy.at(where)) {
                const std::vector<std::string> required = PackageOf(key).RequiredFor(std::nullopt);
                EXPECT_NE(std::find(required.begin(), required.end(), path), required.end())
                    << name << ": the README says the " << where << " package";
            }
        }
    }
}

TEST(ReleasePresets, The0028PresetIs100sShippedFiles)
{
    EXPECT_EQ(tools::ReadFile(Repo() / "presets" / "0.0.28" / "setup.ini"),
              tools::ReadFile(Repo() / "tools" / "release" / "web" / "setup.ini"));
    EXPECT_EQ(tools::ReadFile(Repo() / "presets" / "0.0.28" / "verity-site.json"),
              tools::ReadFile(Repo() / "client" / "web" / "verity-site.json"));
}

TEST(ReleasePresets, TheExtendedPresetIsTheBaseOneWithEveryFixOnFrom120)
{
    const fs::path base = Repo() / "presets" / "0.3.29k";
    const fs::path extended = Repo() / "presets" / "0.3.29k-extended";
    EXPECT_EQ(tools::ReadFile(extended / "setup.ini"), tools::ReadFile(base / "setup.ini"));
    const tools::JsonValue baseSite = tools::ParseJson(tools::ReadFile(base / "verity-site.json"));
    const tools::JsonValue site = tools::ParseJson(tools::ReadFile(extended / "verity-site.json"));
    EXPECT_EQ(baseSite.find("fixes"), nullptr);
    const tools::JsonValue* fixes = site.find("fixes");
    ASSERT_NE(fixes, nullptr);
    std::vector<std::string> on;
    for (const auto& [name, value] : fixes->members) {
        EXPECT_TRUE(value.kind == tools::JsonValue::Kind::Bool && value.boolean) << name;
        on.push_back(name);
    }
    EXPECT_EQ(
        on, (std::vector<std::string>{"npcBalloonQueue", "spellPopupGuard", "discoverSpellTarget", "fkeySpellFallback",
                                      "spellIconUntilCast", "systemTabWrap", "warpClosesQuestDialog",
                                      "actionTimerCountsDate", "mapNameFull"}));
    tools::JsonValue rest = tools::JsonValue::Object();
    for (const auto& [key, value] : site.members) {
        if (key != "fixes") {
            rest.set(key, value);
        }
    }
    tools::JsonWriting sorted;
    sorted.sortKeys = true;
    EXPECT_EQ(tools::WriteJson(rest, sorted), tools::WriteJson(baseSite, sorted));
    EXPECT_NE(tools::ReadFile(extended / "README.txt").find("show_others_tp"), std::string::npos);
    EXPECT_NE(tools::ReadFile(extended / "README.txt").find("view_edge_updates"), std::string::npos);
    // A 1.1.0 package is complete without the extended preset; a 1.2.0 one is not.
    for (const auto& [key, files, added] : std::vector<std::tuple<std::string, Files, std::vector<std::string>>>{
             {"web", Web(), WebPresets1_2()},
             {"windows", Server({"verity-server.exe", "verity-dbtool.exe"}), ServerPresets1_2()}}) {
        SCOPED_TRACE(key);
        const Files without = Without(
            files, [&](const std::string& path) { return std::find(added.begin(), added.end(), path) != added.end(); });
        EXPECT_EQ(Checked(PackageOf(key), without, "1.1.0"), Problems{});
        EXPECT_EQ(Sorted(Checked(PackageOf(key), without, "1.2.0")), Sorted(MissingAll(added)));
    }
}

TEST(ReleasePresets, A100PackageIsCompleteWithoutThe110Files)
{
    for (const auto& [key, files] : std::vector<std::pair<std::string, Files>>{
             {"web", As100(Web())},
             {"windows", As100(Server({"verity-server.exe", "verity-dbtool.exe"}))},
             {"linux", As100(Server({"verity-server", "verity-dbtool"}))}}) {
        SCOPED_TRACE(key);
        EXPECT_EQ(Checked(PackageOf(key), files, "1.0.0"), Problems{});
        const Problems missing = Checked(PackageOf(key), files, "1.1.0");
        EXPECT_FALSE(missing.empty());
        for (const std::string& problem : missing) {
            EXPECT_TRUE(problem.ends_with("required and missing")) << problem;
        }
    }
}

TEST(ReleasePresets, TheToolsAndServerPackagesShipTheMigrationGuideFrom130)
{
    const Layout layout(Repo());
    const std::string guide = tools::ReadFile(Repo() / "docs" / kGuide);
    EXPECT_EQ(ToolsPackageFiles(layout, "1.3.0", {}, DrawnFonts(), "licence").at(kGuide), guide);
    EXPECT_EQ(ServerFiles(layout, "1.3.0", {}).at(kGuide), guide);
    for (const std::string key : {"windows", "linux"}) {
        SCOPED_TRACE(key);
        const Files files = StandIn(key);
        EXPECT_EQ(Checked(PackageOf(key), files, "1.3.0"), Problems{});
        const Files without = Without(files, [](const std::string& path) { return path == kGuide; });
        EXPECT_EQ(Checked(PackageOf(key), without, "1.2.0"), Problems{});
        EXPECT_EQ(Checked(PackageOf(key), without, "1.3.0"), Problems{std::string(kGuide) + ": required and missing"});
    }
    for (const std::string key : {"tools-windows", "tools-linux"}) { // packages that start at 1.3.0
        SCOPED_TRACE(key);
        const Files without = Without(StandIn(key), [](const std::string& path) { return path == kGuide; });
        EXPECT_EQ(Checked(PackageOf(key), without, "1.3.0"), Problems{std::string(kGuide) + ": required and missing"});
    }
    EXPECT_TRUE(Contains(Checked(PackageOf("web"), Merged(Web(), {{kGuide, guide}}), "1.3.0"),
                         std::string(kGuide) + ": not on the web allow-list"));
}

TEST(ReleaseTools, EachToolsPackageHoldsItsOwnOSsPrograms)
{
    EXPECT_EQ(ToolProgramFiles(true), (std::vector<std::string>{"verity-worldtool.exe", "verity-assets.exe",
                                                                "verity-soundfont.exe", "verity-egfpatch.exe"}));
    EXPECT_EQ(ToolProgramFiles(false),
              (std::vector<std::string>{"verity-worldtool", "verity-assets", "verity-soundfont", "verity-egfpatch"}));
    EXPECT_EQ(PackageFile("1.3.0", PackageOf("tools-windows")), "eo-verity-1.3.0-tools-windows-x64.zip");
    EXPECT_EQ(PackageFile("1.3.0", PackageOf("tools-linux")), "eo-verity-1.3.0-tools-linux-x64.tar.gz");
    for (const bool windows : {true, false}) {
        const std::string key = windows ? "tools-windows" : "tools-linux";
        SCOPED_TRACE(key);
        const Package& package = PackageOf(key);
        EXPECT_EQ(Checked(package, StandIn(key), "1.3.0"), Problems{});
        for (const std::string& program : ToolProgramFiles(windows)) {
            EXPECT_EQ(
                Checked(package, Without(StandIn(key), [&](const std::string& p) { return p == program; }), "1.3.0"),
                Problems{program + ": required and missing"});
        }
        // the other OS's programs, and scripts of any name, have no place
        for (const std::string& other : ToolProgramFiles(!windows)) {
            EXPECT_TRUE(Contains(Checked(package, Merged(StandIn(key), {{other, "x"}}), "1.3.0"),
                                 other + ": not on the " + package.name + " allow-list"));
        }
        for (const std::string script : {"script.py", "sub/script.py", "script.sh", "script.bat"}) {
            EXPECT_TRUE(Contains(Checked(package, Merged(StandIn(key), {{script, "# py"}}), "1.3.0"),
                                 script + ": not on the " + package.name + " allow-list"));
        }
    }
    const Files packed = ToolsPackageFiles(Layout(Repo()), "1.3.0", {}, DrawnFonts(), "licence");
    for (const std::string name : {"startup-assets.json", "startup-assets-0.3.29k.json"}) {
        EXPECT_EQ(packed.at(name), tools::ReadFile(Repo() / "client" / "tools" / name));
        EXPECT_NE(tools::ParseJson(packed.at(name)).find("stages"), nullptr);
    }
    EXPECT_EQ(packed.at("LICENSE-GeneralUser-GS.txt"), "licence");
}

TEST(ReleaseClient, EachClientPackageHoldsBothGameVersionsForItsOSAndNoData)
{
    EXPECT_EQ(ClientProgramFiles(true), (std::vector<std::string>{"verity_client.exe", "verity_client-0.3.29k.exe"}));
    EXPECT_EQ(ClientProgramFiles(false), (std::vector<std::string>{"verity_client", "verity_client-0.3.29k"}));
    EXPECT_EQ(PackageFile("1.3.0", PackageOf("client-windows")), "eo-verity-1.3.0-client-windows-x86.zip");
    EXPECT_EQ(PackageFile("1.3.0", PackageOf("client-linux")), "eo-verity-1.3.0-client-linux-x86.tar.gz");
    EXPECT_EQ(PackageFile("1.3.0", PackageOf("client-macos")), "eo-verity-1.3.0-client-macos-arm64.tar.gz");
    for (const std::string key : {"client-windows", "client-linux", "client-macos"}) {
        const bool windows = key == "client-windows";
        SCOPED_TRACE(key);
        const Package& package = PackageOf(key);
        EXPECT_EQ(Checked(package, StandIn(key), "1.3.0"), Problems{});
        for (const std::string& program : ClientProgramFiles(windows)) {
            EXPECT_EQ(
                Checked(package, Without(StandIn(key), [&](const std::string& p) { return p == program; }), "1.3.0"),
                Problems{program + ": required and missing"});
        }
        for (const std::string& other : ClientProgramFiles(!windows)) {
            EXPECT_TRUE(Contains(Checked(package, Merged(StandIn(key), {{other, "x"}}), "1.3.0"),
                                 other + ": not on the " + package.name + " allow-list"));
        }
        // never the player's data, fonts, music bank or the TDx library, wherever they sit
        for (const std::string denied : {"data-0.0.28/gfx/gfx001.egf", "data-0.0.28/verity/fonts/Arial-7.eofont",
                                         "data-0.0.28/verity/music/GeneralUser-GS.sf2", "gm.dls", "pub/dat001.eif",
                                         "TDx_Draw_Library.lib", "fonts/Arial-7.eofont"}) {
            EXPECT_FALSE(Checked(package, Merged(StandIn(key), {{denied, "x"}}), "1.3.0").empty()) << denied;
        }
    }
    // the Linux desktop entry is the Linux package's alone
    for (const std::string entry : {"verity-client.desktop", "verity-client.png"}) {
        EXPECT_TRUE(
            Contains(Checked(PackageOf("client-macos"), Merged(StandIn("client-macos"), {{entry, "x"}}), "1.3.0"),
                     entry + ": not on the client-macos-arm64 allow-list"));
    }
    // the files as staged: the setup.ini a player fills in, each version's preset, and the Linux desktop entry
    const Layout layout(Repo());
    const Files windowsFiles = ClientFiles(layout, "1.3.0", ClientOs::Windows, {});
    EXPECT_EQ(windowsFiles.at("examples/setup.ini"),
              tools::ReadFile(Repo() / "tools" / "release" / "client" / "setup.ini"));
    EXPECT_EQ(windowsFiles.at("presets/0.3.29k/setup.ini"),
              tools::ReadFile(Repo() / "presets" / "0.3.29k" / "setup.ini"));
    EXPECT_EQ(windowsFiles.count("verity-client.desktop"), 0U);
    const Files linuxFiles = ClientFiles(layout, "1.3.0", ClientOs::Linux, {});
    EXPECT_NE(linuxFiles.at("verity-client.desktop").find("Exec="), std::string::npos);
    EXPECT_EQ(linuxFiles.at("verity-client.png").substr(1, 3), "PNG");
    // each system's own QUICKSTART
    const Files macosFiles = ClientFiles(layout, "1.3.0", ClientOs::Macos, {});
    EXPECT_EQ(macosFiles.count("verity-client.desktop"), 0U);
    EXPECT_EQ(macosFiles.at("examples/setup.ini"), windowsFiles.at("examples/setup.ini"));
    const auto quickstart = [](const char* folder) {
        return tools::ReadFile(Repo() / "tools" / "release" / folder / "QUICKSTART.md");
    };
    EXPECT_EQ(windowsFiles.at("QUICKSTART.md"), quickstart("client-windows"));
    EXPECT_EQ(linuxFiles.at("QUICKSTART.md"), quickstart("client-linux"));
    EXPECT_EQ(macosFiles.at("QUICKSTART.md"), quickstart("client-macos"));
}

TEST(ReleaseClient, AMacosProgramsLibrariesAreRead)
{
    EXPECT_EQ(ReadMachO(MachOImage(SystemDylibs())).dylibs, SystemDylibs());
    const MachO weak = ReadMachO(MachOImage({"/usr/lib/libSystem.B.dylib"}, kCpuArm64, kExecute,
                                            {"/System/Library/Frameworks/GameController.framework/GameController"}));
    EXPECT_EQ(weak.dylibs,
              (std::vector<std::string>{"/usr/lib/libSystem.B.dylib",
                                        "/System/Library/Frameworks/GameController.framework/GameController"}));
    EXPECT_EQ(weak.cpuType, kCpuArm64);
    EXPECT_EQ(weak.fileType, kExecute);
    EXPECT_EQ(ReadMachO(MachOImage({})).dylibs, (std::vector<std::string>{}));
    // not a thin 64-bit Mach-O: a Linux or Windows program, a universal binary, a load command cut short
    const std::string image = MachOImage(SystemDylibs());
    for (const std::string& notMachO : {std::string("\x7f"
                                                    "ELF verity_client"),
                                        PeImage({"KERNEL32.dll"}), std::string("\xca\xfe\xba\xbe\0\0\0\x02"),
                                        image.substr(0, 40), std::string("\xcf\xfa")}) {
        EXPECT_FALSE(ReleaseErrorOf([&] { ReadMachO(notMachO); }).empty());
    }
    EXPECT_NE(ReleaseErrorOf([&] { ReadMachO("\xca\xfe\xba\xbe\0\0\0\x02"); }).find("universal"), std::string::npos);
    for (const std::string dylib : {"/usr/lib/libc++.1.dylib", "/System/Library/Frameworks/Metal.framework/Metal"}) {
        EXPECT_TRUE(IsSystemLibrary(dylib)) << dylib;
    }
    for (const std::string dylib : {"/opt/homebrew/lib/libSDL3.0.dylib", "@rpath/libSDL3.0.dylib",
                                    "/usr/local/lib/libSDL3.dylib", "libc++.dylib", "/usr/libx/a.dylib"}) {
        EXPECT_FALSE(IsSystemLibrary(dylib)) << dylib;
    }
}

TEST(ReleaseClient, AMacosClientThatIsNotASelfContainedArm64ProgramIsRefused)
{
    EXPECT_EQ(CheckMacosClient(StandIn("client-macos")), Problems{});
    const Files bad = Merged(
        StandIn("client-macos"),
        {{"verity_client",
          MachOImage({"/usr/lib/libSystem.B.dylib", "/opt/homebrew/lib/libSDL3.0.dylib", "@rpath/libc++.1.dylib"})},
         {"verity_client-0.3.29k", MachOImage(SystemDylibs(), kCpuX86_64)}});
    EXPECT_EQ(CheckMacosClient(bad),
              (Problems{"verity_client: links /opt/homebrew/lib/libSDL3.0.dylib, @rpath/libc++.1.dylib, which a "
                        "player's Mac does not have: link it statically",
                        "verity_client-0.3.29k: not an arm64 program"}));
    EXPECT_EQ(CheckMacosClient(
                  Merged(StandIn("client-macos"), {{"verity_client", MachOImage(SystemDylibs(), kCpuArm64, kDylib)}})),
              Problems{"verity_client: not an executable"});
    EXPECT_EQ(CheckMacosClient(Merged(StandIn("client-macos"), {{"verity_client", "\x7f"
                                                                                  "ELF"}}))
                  .size(),
              1U);
    // such a package is not packed, and one made anyway does not verify
    Folder folder;
    EXPECT_NE(ReleaseErrorOf([&] { PackInto(folder, "client-macos", bad); }).find("verity_client: links"),
              std::string::npos);
    const Package package = PackageOf("client-macos");
    Files made = bad;
    made[kManifest] = ManifestText(made);
    const fs::path target = folder.path() / PackageFile(Ver(), package);
    WriteArchive(target, PackageStem(Ver(), package), package.archive, made, kWhen);
    const Problems problems = Verify(target, package, Ver());
    const std::string name = tools::AsUtf8(target.filename().string());
    EXPECT_EQ(std::count_if(problems.begin(), problems.end(),
                            [&](const std::string& p) { return p.rfind(name + ": verity_client", 0) == 0; }),
              2);
    // the other packages' programs are not looked at
    EXPECT_EQ(CheckMacosClient(StandIn("client-linux")).size(), 2U);
    EXPECT_EQ(CheckMacosClient(StandIn("client-windows")), Problems{});
}

TEST(ReleaseClient, AWindowsProgramsImportsAreRead)
{
    EXPECT_EQ(ImportedDlls(PeImage({"KERNEL32.dll", "USER32.dll"}, {"WINMM.dll"})),
              (std::vector<std::string>{"KERNEL32.dll", "USER32.dll", "WINMM.dll"}));
    EXPECT_EQ(ImportedDlls(PeImage({"KERNEL32.dll"}, {}, true)), (std::vector<std::string>{"KERNEL32.dll"}));
    EXPECT_EQ(ImportedDlls(PeImage({})), (std::vector<std::string>{}));
    for (const std::string& notPe : {std::string("MZ verity_client.exe"),
                                     std::string("\x7f"
                                                 "ELF"),
                                     PeImage({"KERNEL32.dll"}).substr(0, 0x410)}) {
        EXPECT_FALSE(ReleaseErrorOf([&] { ImportedDlls(notPe); }).empty());
    }
    for (const std::string dll : {"MSVCP140.dll", "VCRUNTIME140.dll", "vcruntime140_1.dll", "msvcp140_atomic_wait.dll",
                                  "api-ms-win-crt-runtime-l1-1-0.dll", "API-MS-WIN-CRT-HEAP-L1-1-0.DLL"}) {
        EXPECT_TRUE(IsRuntimeDll(dll)) << dll;
    }
    for (const std::string dll : {"KERNEL32.dll", "USER32.dll", "api-ms-win-core-synch-l1-2-0.dll", "msvcrt.dll"}) {
        EXPECT_FALSE(IsRuntimeDll(dll)) << dll;
    }
}

TEST(ReleaseClient, AWindowsClientThatImportsTheVisualCppRuntimeIsRefused)
{
    EXPECT_EQ(CheckClientImports(StandIn("client-windows")), Problems{});
    // the dynamic CRT's imports, in the import table or delay-loaded, and bytes that are no program at all
    const Files dynamic =
        Merged(StandIn("client-windows"),
               {{"verity_client.exe",
                 PeImage({"KERNEL32.dll", "MSVCP140.dll", "VCRUNTIME140.dll", "api-ms-win-crt-runtime-l1-1-0.dll"})},
                {"verity_client-0.3.29k.exe", PeImage({"KERNEL32.dll"}, {"VCRUNTIME140.dll"})}});
    EXPECT_EQ(CheckClientImports(dynamic),
              (Problems{"verity_client.exe: imports MSVCP140.dll, VCRUNTIME140.dll, api-ms-win-crt-runtime-l1-1-0.dll, "
                        "the Visual C++ runtime a player would have to install: build it with the static CRT",
                        "verity_client-0.3.29k.exe: imports VCRUNTIME140.dll, the Visual C++ runtime a player would "
                        "have to install: build it with the static CRT"}));
    EXPECT_EQ(CheckClientImports(Merged(StandIn("client-windows"), {{"verity_client.exe", "MZ"}})).size(), 1U);
    // such a package is not packed, and one made anyway does not verify; the Linux one holds no Windows client
    Folder folder;
    EXPECT_NE(ReleaseErrorOf([&] {
                  PackInto(folder, "client-windows", dynamic);
              }).find("verity_client.exe: imports MSVCP140.dll"),
              std::string::npos);
    const Package package = PackageOf("client-windows");
    Files made = dynamic;
    made[kManifest] = ManifestText(made);
    const fs::path target = folder.path() / PackageFile(Ver(), package);
    WriteArchive(target, PackageStem(Ver(), package), package.archive, made, kWhen);
    const Problems problems = Verify(target, package, Ver());
    const std::string name = tools::AsUtf8(target.filename().string());
    EXPECT_EQ(std::count_if(problems.begin(), problems.end(),
                            [&](const std::string& p) { return p.rfind(name + ": verity_client", 0) == 0; }),
              2);
    EXPECT_EQ(CheckClientImports(StandIn("client-linux")), Problems{});
}

TEST(ReleaseClient, TheLinuxAndMacosClientProgramsAreExecutable)
{
    Folder folder;
    for (const std::string key : {"client-linux", "client-macos"}) {
        SCOPED_TRACE(key);
        const fs::path target = PackInto(folder, key, StandIn(key));
        const std::string tar = Gunzip(tools::ReadFile(target));
        std::map<std::string, std::string> modes;
        for (std::size_t at = 0; at + 512 <= tar.size(); at += 512) {
            const std::string block = tar.substr(at, 512);
            if (block.find_first_not_of('\0') == std::string::npos) {
                break;
            }
            const std::string name = block.substr(0, block.find('\0'));
            if (block[156] == '0') {
                modes[name.substr(name.find('/') + 1)] = block.substr(100, 7);
            }
            at += static_cast<std::size_t>((std::stoull(block.substr(124, 11), nullptr, 8) + 511) / 512 * 512);
        }
        for (const std::string& program : ClientProgramFiles(false)) {
            EXPECT_EQ(modes.at(program), "0000755") << program;
        }
        EXPECT_EQ(modes.at("examples/setup.ini"), "0000644");
        if (key == "client-linux") {
            EXPECT_EQ(modes.at("verity-client.desktop"), "0000644");
        }
    }
}

TEST(ReleaseMacos, ThePackagesAreTheLinuxOnesWithoutDocker)
{
    EXPECT_EQ(PackageFile("1.3.0", PackageOf("macos")), "eo-verity-1.3.0-server-macos-arm64.tar.gz");
    EXPECT_EQ(PackageFile("1.3.0", PackageOf("tools-macos")), "eo-verity-1.3.0-tools-macos-arm64.tar.gz");
    const Files server = Server({"verity-server", "verity-dbtool", "verity-worldtool"});
    EXPECT_EQ(Checked(PackageOf("macos"), server, "1.3.0"), Problems{});
    for (const std::string program : {"verity-server", "verity-dbtool", "verity-worldtool"}) {
        EXPECT_EQ(
            Checked(PackageOf("macos"), Without(server, [&](const std::string& p) { return p == program; }), "1.3.0"),
            Problems{program + ": required and missing"});
    }
    // the Compose stack runs the Linux programs: not in the macOS tarball
    const Problems docker = Checked(PackageOf("macos"), StandIn("linux"), "1.3.0");
    EXPECT_FALSE(docker.empty());
    for (const std::string& problem : docker) {
        EXPECT_NE(problem.find("not on the server-macos-arm64 allow-list"), std::string::npos) << problem;
    }
    EXPECT_EQ(Checked(PackageOf("tools-macos"), Tools(false), "1.3.0"), Problems{});
    EXPECT_TRUE(
        Contains(Checked(PackageOf("tools-macos"), Merged(Tools(false), {{"verity-assets.exe", "MZ"}}), "1.3.0"),
                 "verity-assets.exe: not on the tools-macos-arm64 allow-list"));
    // the Windows run packs what it packed before: the macOS packages come last, after the clients and the LXC
    // template
    std::vector<std::string> keys;
    for (const Package& package : Packages()) {
        keys.push_back(package.key);
    }
    EXPECT_EQ(keys,
              (std::vector<std::string>{"windows", "linux", "web", "tools-windows", "tools-linux", "client-windows",
                                        "client-linux", "lxc", "lxc-incus", "macos", "tools-macos", "client-macos"}));
}

TEST(ReleaseMacos, TheFacesComeFromAVerifiedToolsPackage)
{
    Folder folder;
    const fs::path tools = PackInto(folder, "tools-linux", StandIn("tools-linux"));
    const Files faces = Without(StandIn("tools-linux"), [](const std::string& p) { return p.rfind("fonts/", 0) != 0; });
    EXPECT_EQ(FacesFrom(tools), faces);
    EXPECT_EQ(faces.count("fonts/Arial-7.eofont"), 1U);
    const fs::path server = PackInto(folder, "linux", StandIn("linux"));
    EXPECT_NE(ReleaseErrorOf([&] { FacesFrom(server); }).find("not a tools package"), std::string::npos);
    EXPECT_NE(ReleaseErrorOf([&] { FacesFrom(folder.path() / "fonts.tar.gz"); }).find("not a eo-verity"),
              std::string::npos);

    EXPECT_TRUE(ParseOptions({"--macos"}).macos);
    const Options o =
        ParseOptions({"--macos", "--fonts-from", "a/eo-verity-1.3.0-tools-linux-x64.tar.gz", "--no-build"});
    EXPECT_EQ(o.fontsFrom, fs::path("a/eo-verity-1.3.0-tools-linux-x64.tar.gz"));
    EXPECT_TRUE(o.noBuild);
    EXPECT_EQ(ParseOptions({"--macos", "--fonts-from=x.tar.gz"}).fontsFrom, fs::path("x.tar.gz"));
    EXPECT_THROW((void)ParseOptions({"--fonts-from", "x.tar.gz"}), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"--macos", "--fonts-from"}), std::invalid_argument);
}

TEST(ReleaseMacos, TheFacesComeFromTheFolderTheWindowsJobDrew)
{
    Folder folder;
    const fs::path faces = folder.path() / "faces";
    const Files expected =
        Without(StandIn("tools-linux"), [](const std::string& p) { return p.rfind("fonts/", 0) != 0; });
    for (const auto& [path, data] : expected) {
        const fs::path file = faces / fs::path(path.substr(6));
        fs::create_directories(file.parent_path());
        tools::WriteFile(file, data);
    }
    EXPECT_EQ(FacesIn(faces), expected);
    EXPECT_EQ(FaceCount(expected), 2U); // fonts/source/ holds no face
    EXPECT_NE(ReleaseErrorOf([&] { FacesIn(folder.path() / "none"); }).find("no such folder"), std::string::npos);
    fs::create_directories(folder.path() / "empty" / "source");
    tools::WriteFile(folder.path() / "empty" / "README.txt", "x");
    EXPECT_NE(ReleaseErrorOf([&] { FacesIn(folder.path() / "empty"); }).find("no .eofont faces"), std::string::npos);

    EXPECT_EQ(ParseOptions({"--macos", "--faces-from", "out/faces"}).facesFrom, fs::path("out/faces"));
    EXPECT_EQ(ParseOptions({"--macos", "--faces-from=f"}).facesFrom, fs::path("f"));
    EXPECT_THROW((void)ParseOptions({"--faces-from", "f"}), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"--macos", "--faces-from", "f", "--fonts-from", "x.tar.gz"}),
                 std::invalid_argument);
}

TEST(ReleaseTools, TheServerPackagesShipTheWorldToolFrom130)
{
    for (const auto& [key, program] : std::vector<std::pair<std::string, std::string>>{
             {"windows", "verity-worldtool.exe"}, {"linux", "verity-worldtool"}}) {
        SCOPED_TRACE(key);
        const Files without = Without(StandIn(key), [&](const std::string& path) { return path == program; });
        EXPECT_EQ(Checked(PackageOf(key), without, "1.2.0"), Problems{});
        EXPECT_EQ(Checked(PackageOf(key), without, "1.3.0"), Problems{program + ": required and missing"});
    }
}

TEST(ReleaseTools, TheLinuxProgramsAreExecutable)
{
    Folder folder;
    const fs::path target = PackInto(folder, "tools-linux", StandIn("tools-linux"));
    const std::string tar = Gunzip(tools::ReadFile(target));
    std::map<std::string, std::string> modes;
    for (std::size_t at = 0; at + 512 <= tar.size(); at += 512) {
        const std::string block = tar.substr(at, 512);
        if (block.find_first_not_of('\0') == std::string::npos) {
            break;
        }
        const std::string name = block.substr(0, block.find('\0'));
        if (block[156] == '0') {
            modes[name.substr(name.find('/') + 1)] = block.substr(100, 7);
        }
        at += static_cast<std::size_t>((std::stoull(block.substr(124, 11), nullptr, 8) + 511) / 512 * 512);
    }
    for (const std::string& program : ToolProgramFiles(false)) {
        EXPECT_EQ(modes.at(program), "0000755") << program;
    }
    EXPECT_EQ(modes.at("startup-assets.json"), "0000644");
}

TEST(ReleaseTools, AProgramNotBuiltIsNamed)
{
    Folder root;
    const Layout layout(root.path());
    root.write("build/windows-clang-release/server/src/tools/world/verity-worldtool.exe", "MZ");
    root.write("build/windows-clang-release/CMakeFiles/verity-assets.exe", "not a build output");
    root.write("out/release-linux-bin/verity-worldtool", "ELF");
    const auto found = BuiltPrograms(layout, true, {"verity-worldtool.exe"});
    EXPECT_EQ(found.at("verity-worldtool.exe"),
              root.path() / "build/windows-clang-release/server/src/tools/world/verity-worldtool.exe");
    const std::string windows = ReleaseErrorOf([&] { BuiltPrograms(layout, true, ToolProgramFiles(true)); });
    EXPECT_NE(windows.find("not built: verity-assets.exe, verity-soundfont.exe, verity-egfpatch.exe ("),
              std::string::npos)
        << windows;
    const std::string linux = ReleaseErrorOf([&] { BuiltPrograms(layout, false, ToolProgramFiles(false)); });
    EXPECT_NE(linux.find("not built: verity-assets, verity-soundfont, verity-egfpatch ("), std::string::npos) << linux;
    root.write("build/windows-clang-release/tests/verity-worldtool.exe", "MZ again");
    EXPECT_NE(
        ReleaseErrorOf([&] { BuiltPrograms(layout, true, {"verity-worldtool.exe"}); }).find("built more than once"),
        std::string::npos);
}

TEST(ReleasePresets, TheLinuxTarballShipsTheDockerFilesAndTheWindowsZipDoesNot)
{
    const std::vector<std::string> docker = {".dockerignore", "docker/compose.yml", "docker/compose.release.yml",
                                             "docker/Dockerfile.release", "docker/Dockerfile.release.dockerignore"};
    std::vector<std::string> layoutPaths;
    for (const auto& entry : DockerLayout()) {
        layoutPaths.push_back(entry.first);
    }
    EXPECT_EQ(layoutPaths, docker);
    Folder scratch;
    Layout layout(Repo());
    layout.dockerSource = scratch.path() / "server-docker";
    for (const auto& entry : DockerLayout()) {
        scratch.write("server-docker/" + entry.second, "# " + entry.second + "\n");
    }
    const Files linux = ServerFiles(layout, "1.3.0", {}, true);
    const Files windows = ServerFiles(layout, "1.3.0", {});
    const Files older = ServerFiles(layout, "1.2.0", {}, true);
    for (const auto& [packed, name] : DockerLayout()) {
        EXPECT_EQ(linux.at(packed), tools::ReadFile(layout.dockerSource / name)); // copied unchanged
    }
    EXPECT_EQ(linux.at(".dockerignore"), "# release-root.dockerignore\n");
    for (const std::string& path : docker) {
        EXPECT_FALSE(windows.contains(path)) << path;
        EXPECT_FALSE(older.contains(path)) << path;
    }
    fs::remove(layout.dockerSource / "compose.yml");
    EXPECT_FALSE(ReleaseErrorOf([&] { ServerFiles(layout, "1.3.0", {}, true); }).empty());

    Folder out;
    const Files at13 = {{"VERSION", "1.3.0\n"}};
    const fs::path tarball = PackInto(out, "linux", Merged(StandIn("linux"), at13), "1.3.0");
    const fs::path zipped = PackInto(out, "windows", Merged(StandIn("windows"), at13), "1.3.0");
    const Files inTarball = ReadArchive(tarball, PackageStem("1.3.0", PackageOf("linux")));
    const Files inZip = ReadArchive(zipped, PackageStem("1.3.0", PackageOf("windows")));
    for (const std::string& path : docker) {
        EXPECT_TRUE(inTarball.contains(path)) << path;
        EXPECT_FALSE(inZip.contains(path)) << path;
    }
    Files dockerFiles;
    for (const std::string& path : docker) {
        dockerFiles[path] = "# x\n";
    }
    const Files without =
        Without(StandIn("linux"), [&](const std::string& path) { return dockerFiles.contains(path); });
    EXPECT_EQ(Checked(PackageOf("linux"), without, "1.3.0"), MissingAll(docker));
    EXPECT_EQ(Checked(PackageOf("linux"), without, "1.2.0"), Problems{});
    const Problems refused = Checked(PackageOf("windows"), Merged(StandIn("windows"), dockerFiles), "1.3.0");
    for (const std::string& path : docker) {
        EXPECT_TRUE(Contains(refused, path + ": not on the server-windows-x64 allow-list")) << path;
    }
}

TEST(ReleasePresets, TheWebPackageHolds0329ksPageFrom110)
{
    const Package web = PackageOf("web");
    for (const std::string& path : WebSite0329k()) {
        SCOPED_TRACE(path);
        EXPECT_EQ(Checked(web, Without(Web(), [&](const std::string& p) { return p == path; }), "1.1.0"),
                  Problems{path + ": required and missing"});
    }
    EXPECT_EQ(Checked(web, Web(), "1.1.0"), Problems{});
    const std::string wasm = std::string(kSite0329k) + "/verity_client.wasm";
    EXPECT_TRUE(Contains(Checked(web, Merged(Web(), {{wasm, std::string("\0asm", 4)}}), "1.1.0"),
                         wasm + ": not on the web allow-list"));
}

TEST(ReleasePresets, ThePacked0329kPageIsItsOperatorBuild)
{
    Folder build;
    const Files page = {{"index.html", "<html>"},
                        {"verity_client-0.3.29k.js", "// K"},
                        {"verity_client-0.3.29k.wasm", std::string("\0asm", 4)},
                        {"verity-loader.js", "// loader"},
                        {"verity-present.js", "// present"},
                        {"verity-build.js", "self.verityTestHooks = false;\n"},
                        {"verity-site.json", R"({"client": {"version": "0.3.29k"}})"},
                        {"verity-version.json", R"({"build": "0123456789abcdef", "version": "1.1.0"})"}};
    for (const auto& [name, data] : page) {
        build.write(name, data);
    }
    build.write("CMakeCache.txt", "not the page");
    build.write("libverity_game_0329k.a", "not the page");
    Files expected;
    for (const auto& [name, data] : page) {
        expected[std::string(kSite0329k) + "/" + name] = data;
    }
    EXPECT_EQ(SiteFiles("1.1.0", kSite0329k, build.path(), "verity_client-0.3.29k", "0.3.29k"), expected);
    build.write("verity-build.js", "self.verityTestHooks = true;\n");
    EXPECT_NE(ReleaseErrorOf([&] {
                  SiteFiles("1.1.0", kSite0329k, build.path(), "verity_client-0.3.29k", "0.3.29k");
              }).find("not the operator release"),
              std::string::npos);
    build.write("verity-build.js", page.at("verity-build.js"));
    build.write("verity-site.json", R"({"drawing": {}})");
    EXPECT_NE(ReleaseErrorOf([&] {
                  SiteFiles("1.1.0", kSite0329k, build.path(), "verity_client-0.3.29k", "0.3.29k");
              }).find("does not load the 0.3.29k client"),
              std::string::npos);
    EXPECT_NE(ReleaseErrorOf([&] {
                  SiteFiles("1.2.0", kSite0329k, build.path(), "verity_client-0.3.29k", "0.0.28");
              }).find("not 1.2.0"),
              std::string::npos);
}

TEST(ReleaseVersion, OneVersionEverywhere)
{
    const Layout layout(Repo());
    const std::string version = Version(layout);
    const tools::JsonValue manifest = tools::ParseJson(tools::ReadFile(Repo() / "vcpkg.json"));
    const tools::JsonValue* string = manifest.find("version-string");
    ASSERT_NE(string, nullptr);
    EXPECT_EQ(string->text, version) << "vcpkg.json's version-string is not VERSION";
    EXPECT_TRUE(ChangelogHas(layout, version)) << "CHANGELOG.md has no '## " << version << "' entry";
    // An "## Unreleased" entry may stand above it: the next version's draft.
    for (const std::string& line : tools::SplitLines(tools::ReadFile(Repo() / "CHANGELOG.md"))) {
        if (line.starts_with("## ") && tools::StripBlanks(line) != "## Unreleased") {
            EXPECT_EQ(line, "## " + version) << "the newest released CHANGELOG.md entry is not VERSION";
            break;
        }
    }
}

// The first line of a command block that downloads a release from GitHub: the newest release's version, looked up
// by a shell or by PowerShell. The line after it pins a release in a comment (kPin, then a pinned line).
constexpr std::string_view kShellLookup =
    R"x(VERSION=$(curl -fsSL https://api.github.com/repos/ExileStudios/eo-verity/releases/latest)x"
    R"x( | sed -n 's/.*"tag_name": *"v\([^"]*\)".*/\1/p'))x";
constexpr std::string_view kPowerShellLookup =
    R"x($VERSION = (Invoke-RestMethod https://api.github.com/repos/ExileStudios/eo-verity/releases/latest))x"
    R"x(.tag_name.TrimStart('v'))x";
constexpr std::string_view kPin = "# or pin a release: ";
constexpr std::string_view kDownload = "github.com/ExileStudios/eo-verity/releases/download/";

bool IsLookup(std::string_view line)
{
    return line.starts_with("VERSION=$(") || line.starts_with("$VERSION = (");
}

// The version a pinned line names (`VERSION=1.3.0` in a shell, `$VERSION = "1.3.0"` in PowerShell, either alone or
// after kPin); nothing for any other line.
std::optional<std::string> PinnedVersion(std::string_view line)
{
    if (line.starts_with(kPin)) {
        line.remove_prefix(kPin.size());
    }
    if (line.starts_with("VERSION=") && !IsLookup(line)) {
        return std::string(line.substr(8));
    }
    if (line.starts_with("$VERSION = \"") && line.ends_with("\"") && line.size() > 13) {
        return std::string(line.substr(12, line.size() - 13));
    }
    return std::nullopt;
}

// The command blocks' version lines under `root`: every .md file in docs/ and each tools/release/*/QUICKSTART.md.
// A problem is: a pinned line that names another version than `version`; a lookup line not exactly kShellLookup or
// kPowerShellLookup; a block that downloads from GitHub without a lookup as its first line and a pin comment as its
// second (a block that only unpacks a file the reader has may pin with a plain line); a file name still written with
// the old `VERSION` placeholder. `lines` counts the pinned lines found.
Problems DocVersionProblems(const fs::path& root, const std::string& version, int& lines)
{
    std::vector<fs::path> files;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(root / "docs")) {
        if (entry.is_regular_file() && entry.path().extension() == ".md") {
            files.push_back(entry.path());
        }
    }
    for (const fs::directory_entry& entry : fs::directory_iterator(root / "tools" / "release")) {
        if (entry.is_directory() && fs::is_regular_file(entry.path() / "QUICKSTART.md")) {
            files.push_back(entry.path() / "QUICKSTART.md");
        }
    }
    std::sort(files.begin(), files.end());
    Problems problems;
    lines = 0;
    for (const fs::path& file : files) {
        const std::string name = fs::relative(file, root).generic_string();
        int number = 0;
        int opened = 0;
        std::vector<std::string> block;
        for (const std::string& raw : tools::SplitLines(tools::ReadFile(file))) {
            ++number;
            const std::string line = tools::StripBlanks(raw);
            const std::string where = name + ":" + std::to_string(number);
            if (line.starts_with("```")) {
                if (opened == 0) {
                    opened = number;
                    block.clear();
                    continue;
                }
                const bool downloads = std::any_of(block.begin(), block.end(), [](const std::string& text) {
                    return text.find(kDownload) != std::string::npos;
                });
                if (downloads && (block.size() < 2 || !IsLookup(block[0]) || !block[1].starts_with(kPin) ||
                                  !PinnedVersion(block[1]))) {
                    problems.push_back(name + ":" + std::to_string(opened) +
                                       ": a block that downloads from GitHub does not open with the latest-release "
                                       "lookup and its pinned release");
                }
                opened = 0;
                continue;
            }
            if (opened != 0) {
                block.push_back(line);
            }
            if (line.find("eo-verity-VERSION") != std::string::npos || line.find("/vVERSION/") != std::string::npos) {
                problems.push_back(where + ": a file name with the VERSION placeholder: " + line);
            }
            if (IsLookup(line) && line != kShellLookup && line != kPowerShellLookup) {
                problems.push_back(where + ": not the latest-release lookup: " + line);
            }
            if (const std::optional<std::string> pinned = PinnedVersion(line)) {
                ++lines;
                if (*pinned != version) {
                    problems.push_back(where + ": " + line + " is not VERSION's " + version);
                }
            }
        }
    }
    return problems;
}

std::string Lines(const Problems& problems)
{
    std::string text;
    for (const std::string& problem : problems) {
        text += problem + "\n";
    }
    return text;
}

TEST(ReleaseVersion, TheDocsCommandsNameVERSION)
{
    const std::string version = Version(Layout(Repo()));
    int lines = 0;
    const Problems problems = DocVersionProblems(Repo(), version, lines);
    EXPECT_TRUE(problems.empty()) << Lines(problems);
    EXPECT_GT(lines, 0) << "no VERSION= line in docs/ or tools/release/*/QUICKSTART.md";
}

TEST(ReleaseVersion, ADocsVersionLineThatIsNotVERSIONIsNamed)
{
    const std::string download = "https://github.com/ExileStudios/eo-verity/releases/download/v$VERSION/x.tar.xz\n";
    Folder folder;
    folder.write("docs/server/A.md", "```\n" + std::string(kShellLookup) +
                                         "\n# or pin a release: VERSION=1.2.3\nwget " + download + "```\n");
    folder.write("docs/B.md", "```\nVERSION=1.2.2\ntar xzf eo-verity-$VERSION-x.tar.gz\n```\n");
    folder.write("docs/C.md", "```\nVERSION=1.2.3\nwget " + download + "```\n");
    folder.write("docs/D.md",
                 "```\nVERSION=$(curl https://api.github.com/repos/ExileStudios/eo-verity/releases/latest)\n"
                 "# or pin a release: VERSION=1.2.3\nwget " +
                     download + "```\n");
    folder.write("tools/release/lxc/QUICKSTART.md", "   ```powershell\n   " + std::string(kPowerShellLookup) +
                                                        "\n   # or pin a release: $VERSION = \"1.2.4\"\n"
                                                        "   Invoke-WebRequest " +
                                                        download + "   ```\n");
    folder.write("tools/release/web/QUICKSTART.md", "tar xzf eo-verity-VERSION-web.zip\n");
    int lines = 0;
    const Problems problems = DocVersionProblems(folder.path(), Ver(), lines);
    EXPECT_EQ(lines, 5);
    ASSERT_EQ(problems.size(), 5u) << Lines(problems);
    EXPECT_EQ(problems[0], "docs/B.md:2: VERSION=1.2.2 is not VERSION's 1.2.3");
    EXPECT_EQ(problems[1], "docs/C.md:1: a block that downloads from GitHub does not open with the latest-release "
                           "lookup and its pinned release");
    EXPECT_EQ(problems[2], "docs/D.md:2: not the latest-release lookup: VERSION=$(curl "
                           "https://api.github.com/repos/ExileStudios/eo-verity/releases/latest)");
    EXPECT_EQ(problems[3],
              "tools/release/lxc/QUICKSTART.md:3: # or pin a release: $VERSION = \"1.2.4\" is not VERSION's 1.2.3");
    EXPECT_NE(problems[4].find("tools/release/web/QUICKSTART.md:1: a file name with the VERSION placeholder"),
              std::string::npos);
}

TEST(ReleaseVersion, VersionsCompareAsNumbers)
{
    EXPECT_GT(VersionKey("1.10.0"), VersionKey("1.9.0"));
    EXPECT_EQ(VersionKey("1.3.0"), (std::vector<int>{1, 3, 0}));
    EXPECT_FALSE(ReleaseErrorOf([] { VersionKey("1.x.0"); }).empty());
}

TEST(ReleaseBuilt, BuiltPackages)
{
    const fs::path folder = Repo() / "out" / "release";
    const std::string version = Version(Layout(Repo()));
    std::vector<fs::path> built;
    if (fs::is_directory(folder)) {
        for (const auto& entry : fs::directory_iterator(folder)) {
            if (tools::AsUtf8(entry.path().filename().string()).starts_with("eo-verity-" + version + "-")) {
                built.push_back(entry.path());
            }
        }
    }
    if (built.empty()) {
        GTEST_SKIP() << "no packages in out/release (verity-release)";
    }
    std::sort(built.begin(), built.end());
    std::vector<std::string> names;
    for (const fs::path& path : built) {
        SCOPED_TRACE(path.filename().string());
        EXPECT_EQ(Verify(path, PackageFor(path, version), version), Problems{});
        names.push_back(tools::AsUtf8(path.filename().string()));
    }
    std::vector<std::string> summed;
    for (const std::string& line : tools::SplitLines(tools::ReadFile(folder / "SHA256SUMS"))) {
        const std::string name = line.substr(line.find("  ") + 2);
        summed.push_back(name);
        EXPECT_EQ(tools::Sha256Hex(tools::ReadFile(folder / name)), line.substr(0, line.find("  "))) << name;
    }
    std::sort(summed.begin(), summed.end());
    EXPECT_EQ(summed, names);
}

// --- the LXC template (1.3.0) -----------------------------------------------------------------------------------

using test::TarItem;

// A stand-in root file system as server/lxc/Dockerfile writes one: Debian's links and files the checks read, EO
// Verity's files with their manifest, the server folder; `change` edits the items before they are written.
std::string StandInRootfs(const std::function<void(std::vector<TarItem>&)>& change = nullptr)
{
    Files ours;
    for (const std::string& path : LxcFiles()) {
        ours[path] = "# " + path + "\n";
    }
    const std::string share = std::string(kLxcShare) + "/";
    ours[share + "VERSION"] = Ver() + "\n";
    ours.erase(share + kManifest);
    Files listed = ours;
    listed[kManifest] = "";
    ours[share + kManifest] = ManifestText(listed);
    std::vector<TarItem> items = {
        {"./", '5', 0755, 0, "", ""},
        {"./dev", '5', 0755, 0, "", ""},
        {"./sbin", '2', 0777, 0, "", "usr/sbin"},
        {"./srv/eo", '5', 0750, 10001, "", ""},
        {"./usr/sbin/init", '2', 0777, 0, "", "../lib/systemd/systemd"},
        {"./etc/os-release", '2', 0777, 0, "", "../usr/lib/os-release"},
        {"./etc/systemd/system/multi-user.target.wants/verity-server.service", '2', 0777, 0, "",
         "/usr/lib/systemd/system/verity-server.service"},
        {"./etc/systemd/system/systemd-networkd.service", '2', 0777, 0, "", "/dev/null"},
        {"./etc/systemd/system/systemd-networkd.socket", '2', 0777, 0, "", "/dev/null"},
        {"./usr/lib/os-release", '0', 0644, 0, "PRETTY_NAME=\"Debian GNU/Linux 13 (trixie)\"\nID=debian\n", ""},
        {"./etc/debian_version", '0', 0644, 0, "13.2\n", ""},
        {"./etc/passwd", '0', 0644, 0, "root:x:0:0:root:/root:/bin/bash\nverity:x:10001:10001::/srv/eo:/x\n", ""},
        {"./etc/network/interfaces", '0', 0644, 0, "auto eth0\niface eth0 inet dhcp\n", ""},
        {"./etc/hostname", '0', 0644, 0, "eo-verity\n", ""},
        {"./etc/hosts", '0', 0644, 0, "127.0.0.1 localhost\n", ""},
        {"./usr/lib/systemd/systemd", '0', 0755, 0, "ELF systemd", ""},
    };
    for (const auto& [path, data] : ours) {
        items.push_back({"./" + path, '0', path.starts_with("usr/local/bin/") ? 0755U : 0644U, 0, data, ""});
    }
    if (change) {
        change(items);
    }
    return test::TarOf(items);
}

fs::path WriteLxc(const Folder& folder, const std::string& tar, const std::string& version = Ver())
{
    const fs::path target = folder.path() / PackageFile(version, PackageOf("lxc"));
    tools::WriteFile(target, Xz(tar));
    return target;
}

TarItem& ItemNamed(std::vector<TarItem>& items, const std::string& name)
{
    for (TarItem& item : items) {
        if (item.name == name) {
            return item;
        }
    }
    throw std::out_of_range(name);
}

TEST(ReleaseLxc, TheTemplateAndItsIncusMetadataAreListedPackages)
{
    const Package lxc = PackageOf("lxc");
    const Package incus = PackageOf("lxc-incus");
    EXPECT_TRUE(lxc.rootfs);
    EXPECT_TRUE(incus.rootfs);
    EXPECT_EQ(PackageFile("1.3.0", lxc), "eo-verity-1.3.0-lxc-amd64.tar.xz");
    EXPECT_EQ(PackageFile("1.3.0", incus), "eo-verity-1.3.0-lxc-incus-metadata.tar.xz");
    EXPECT_EQ(PackageFor("eo-verity-1.3.0-lxc-amd64.tar.xz", "1.3.0").key, lxc.key);
    // EO Verity's files at the Docker image's places
    EXPECT_EQ(LxcPath("verity-server"), "usr/local/bin/verity-server");
    EXPECT_EQ(LxcPath("verity-worldtool"), "usr/local/bin/verity-worldtool");
    EXPECT_EQ(LxcPath("config/verity.example.ini"), "usr/share/verity/verity.example.ini");
    EXPECT_EQ(LxcPath("sql/schema.sqlite.sql"), "usr/share/verity/sql/schema.sqlite.sql");
    const std::vector<std::string> required = lxc.RequiredFor("1.3.0");
    for (const std::string path : {"usr/local/bin/verity-dbtool", "usr/share/verity/MANIFEST.txt",
                                   "usr/share/verity/LICENSE", "usr/share/verity/presets/0.3.29k/verity.ini.fragment",
                                   kLxcUnit, "usr/lib/os-release", "usr/lib/systemd/systemd"}) {
        EXPECT_NE(std::find(required.begin(), required.end(), path), required.end()) << path;
    }
}

TEST(ReleaseLxc, AStandInRootfsVerifies)
{
    Folder folder;
    EXPECT_EQ(Verify(WriteLxc(folder, StandInRootfs()), PackageOf("lxc"), Ver()), Problems{});
}

TEST(ReleaseLxc, WhatAContainerMustNotShareOrMissStopsIt)
{
    struct Case {
        std::string problem;
        std::function<void(std::vector<TarItem>&)> change;
    };
    const std::string bin = "./usr/local/bin/verity-server";
    const std::vector<Case> cases = {
        {"etc/machine-id: set", [](auto& items) { items.push_back({"./etc/machine-id", '0', 0444, 0, "abc\n", ""}); }},
        {"etc/ssh/ssh_host_ed25519_key: an ssh host key",
         [](auto& items) { items.push_back({"./etc/ssh/ssh_host_ed25519_key", '0', 0600, 0, "k", ""}); }},
        {"run/lock: in run/", [](auto& items) { items.push_back({"./run/lock", '5', 0755, 0, "", ""}); }},
        {"usr/local/bin/verity-server: not root's with permissions 0755",
         [&](auto& items) { ItemNamed(items, bin).mode = 0644; }},
        {"srv/eo: not a folder of uid 10001", [](auto& items) { ItemNamed(items, "./srv/eo").uid = 0; }},
        {"usr/sbin/init: not a link to /systemd",
         [](auto& items) { ItemNamed(items, "./usr/sbin/init").target = "/bin/sh"; }},
        {"etc/systemd/system/multi-user.target.wants/verity-server.service: not a link",
         [](auto& items) {
             std::erase_if(items,
                           [](const TarItem& item) { return item.name.ends_with("wants/verity-server.service"); });
         }},
        {"etc/systemd/system/systemd-networkd.service: not a link to /dev/null (masked: ifupdown manages the network)",
         [](auto& items) {
             std::erase_if(items, [](const TarItem& item) { return item.name.ends_with("/systemd-networkd.service"); });
         }},
        {"usr/share/verity/maps/00001.emf: denied",
         [](auto& items) { items.push_back({"./usr/share/verity/maps/00001.emf", '0', 0644, 0, "EMF", ""}); }},
        {"srv/eo/config/server.ini: denied",
         [](auto& items) { items.push_back({"./srv/eo/config/server.ini", '0', 0644, 0, "port=8078\n", ""}); }},
        {"root/notes.txt: denied: it contains PRIVATE KEY-----",
         [](auto& items) {
             items.push_back({"./root/notes.txt", '0', 0600, 0, "-----BEGIN OPENSSH PRIVATE KEY-----\n", ""});
         }},
        {"opt/extra: not on the lxc-amd64 allow-list",
         [](auto& items) { items.push_back({"./opt/extra", '0', 0644, 0, "x", ""}); }},
        {"usr/share/verity/VERSION: its SHA-256 differs from MANIFEST.txt",
         [](auto& items) { ItemNamed(items, "./usr/share/verity/VERSION").data = "9.9.9\n"; }},
        {"usr/local/bin/verity-extra: in the package, not in MANIFEST.txt",
         [](auto& items) { items.push_back({"./usr/local/bin/verity-extra", '0', 0755, 0, "ELF", ""}); }},
        {"usr/lib/os-release: required and missing",
         [](auto& items) {
             std::erase_if(items, [](const TarItem& item) { return item.name == "./usr/lib/os-release"; });
         }},
    };
    Folder folder;
    for (const Case& test : cases) {
        SCOPED_TRACE(test.problem);
        const Problems problems = Verify(WriteLxc(folder, StandInRootfs(test.change)), PackageOf("lxc"), Ver());
        EXPECT_TRUE(std::any_of(problems.begin(), problems.end(), [&](const std::string& problem) {
            return problem.find(": " + test.problem) != std::string::npos;
        })) << ::testing::PrintToString(problems);
    }
}

TEST(ReleaseLxc, ADeviceOrAnEntryOutsideTheRootStopsTheReading)
{
    Folder folder;
    for (const TarItem& item : {TarItem{"./dev/null", '3', 0666, 0, "", ""}, TarItem{"../etc/x", '0', 0644, 0, "", ""},
                                TarItem{"/etc/x", '0', 0644, 0, "", ""}}) {
        SCOPED_TRACE(item.name);
        const fs::path target = WriteLxc(folder, StandInRootfs([&](auto& items) { items.push_back(item); }));
        EXPECT_FALSE(ReleaseErrorOf([&] { Verify(target, PackageOf("lxc"), Ver()); }).empty());
    }
}

TEST(ReleaseLxc, TheIncusMetadataNamesTheVersion)
{
    Folder folder;
    const Package incus = PackageOf("lxc-incus");
    const Files metadata = IncusMetadata(Ver(), kWhen);
    EXPECT_NE(metadata.at("metadata.yaml").find("creation_date: 1700000000\n"), std::string::npos);
    EXPECT_NE(metadata.at("metadata.yaml").find("  os: debian\n"), std::string::npos);
    const fs::path target = folder.path() / PackageFile(Ver(), incus);
    auto write = [&](const Files& files) {
        tools::WriteFile(target, Xz(WriteTar("", files, kWhen, [](const std::string&) { return false; })));
    };
    write(metadata);
    EXPECT_EQ(Verify(target, incus, Ver()), Problems{});
    Files other = metadata;
    other["metadata.yaml"] = IncusMetadata("1.0.0", kWhen).at("metadata.yaml");
    write(other);
    EXPECT_FALSE(Verify(target, incus, Ver()).empty());
}

TEST(ReleaseLxc, ThePayloadIsTheLinuxPackagesFilesWithTheUnitAndAManifest)
{
    Folder folder;
    std::map<std::string, fs::path> binaries;
    for (const std::string name : {"verity-server", "verity-dbtool", "verity-worldtool"}) {
        tools::WriteFile(folder.path() / name, "ELF " + name);
        binaries[name] = folder.path() / name;
    }
    const Layout layout(Repo());
    const Files payload = LxcPayload(layout, Ver(), binaries);
    for (const std::string& path : LxcFiles()) {
        EXPECT_TRUE(payload.contains(path)) << path;
    }
    EXPECT_EQ(payload.at(kLxcUnit), tools::ReadFile(Repo() / "server" / "lxc" / "verity-server.service"));
    EXPECT_EQ(payload.at("usr/share/verity/QUICKSTART.md"),
              tools::ReadFile(Repo() / "tools" / "release" / "lxc" / "QUICKSTART.md"));
    EXPECT_EQ(payload.at("usr/local/bin/verity-server"), "ELF verity-server");
    for (const auto& [path, data] : payload) {
        EXPECT_EQ(DeniedReason(path, &data), std::nullopt) << path;
        EXPECT_FALSE(path.starts_with("usr/share/verity/docker/")) << path; // the Docker files stay in the tarball
    }
    Files ours = payload;
    ours[kManifest] = ours.at("usr/share/verity/MANIFEST.txt");
    ours.erase("usr/share/verity/MANIFEST.txt");
    EXPECT_EQ(CheckManifest(ours), Problems{});
}

TEST(ReleaseLxc, TheUnitStartsTheServerAsItsUserOnTheComposePorts)
{
    const std::string unit = tools::ReadFile(Repo() / "server" / "lxc" / "verity-server.service");
    for (const std::string line :
         {"ConditionPathExists=/srv/eo/config/server.ini\n", "User=verity\n", "WorkingDirectory=/srv/eo\n",
          "Environment=VERITY_NETWORK_TCP_PORT=8078\n", "Environment=VERITY_NETWORK_WS_PORT=8079\n",
          "ExecStart=/usr/local/bin/verity-server --root /srv/eo\n", "WantedBy=multi-user.target\n"}) {
        EXPECT_NE(unit.find("\n" + line), std::string::npos) << line;
    }
    // the ports compose.yml's server listens on inside its container
    const std::string compose = tools::ReadFile(Repo() / "server" / "docker" / "compose.yml");
    EXPECT_NE(compose.find("VERITY_NETWORK_TCP_PORT: \"8078\""), std::string::npos);
    EXPECT_NE(compose.find("VERITY_NETWORK_WS_PORT: \"8079\""), std::string::npos);
}

TEST(ReleaseLxc, TheUnitIsOrderedAfterTheNetworkButDoesNotWaitForItToBeOnline)
{
    // A host without DHCP must not hold the server back: network.target for the order (and the save at shutdown),
    // never network-online.target, which waits for an address.
    const std::string unit = tools::ReadFile(Repo() / "server" / "lxc" / "verity-server.service");
    EXPECT_NE(unit.find("\nAfter=network.target\n"), std::string::npos);
    EXPECT_EQ(unit.find("\nWants=network-online.target"), std::string::npos);
    EXPECT_EQ(unit.find("\nAfter=network-online.target"), std::string::npos);
    EXPECT_EQ(unit.find("\nRequires="), std::string::npos);
}

TEST(ReleaseLxc, TheLxcCommandTakesOnlyOutAndNoBuild)
{
    const Options options = ParseOptions({"lxc", "--no-build", "--out", "x"});
    EXPECT_TRUE(options.lxcOnly);
    EXPECT_TRUE(options.noBuild);
    EXPECT_EQ(options.out, fs::path("x"));
    EXPECT_FALSE(ParseOptions({"--no-build"}).lxcOnly);
    EXPECT_THROW(ParseOptions({"lxc", "--no-linux"}), std::invalid_argument);
    EXPECT_THROW(ParseOptions({"lxc", "--verify", "a"}), std::invalid_argument);
}

} // namespace
} // namespace verity::release
