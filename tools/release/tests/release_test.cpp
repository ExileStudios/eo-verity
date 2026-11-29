// verity-release: the packages' allow-list, deny-list and manifest, the archives' reproducibility, and the one
// version. Each package test packs a small stand-in package into a scratch folder, unpacks it again (Verify) and
// checks what came out; the packages verity-release last made (out/release/) are verified the same way.
#include "Release.h"

#include "test_folder.h"

#include "verity/tools/Json.h"
#include "verity/tools/Sha256.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <set>
#include <sstream>

namespace verity::release {
namespace {

using tools::test::Folder;
using Problems = std::vector<std::string>;

const std::string kVer = "1.2.3";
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
            {"VERSION", kVer + "\n"},
            {"LICENSE", "licence text\n"},
            {"THIRD_PARTY_NOTICES.md", "# notices\n"}};
}

Files Server(const std::vector<std::string>& binaries)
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
    for (const std::string& icon : PageIcons()) {
        paths.push_back("site/" + icon);
        paths.push_back(std::string(kSite0329k) + "/" + icon);
    }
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
    for (const auto* list : {&ToolsFiles(), &ToolsSince1_1()}) {
        for (const std::string& path : *list) {
            files[path] = "# " + path + "\n";
        }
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

Files StandIn(const std::string& key)
{
    if (key == "windows") {
        return Server({"verity-server.exe", "verity-dbtool.exe"});
    }
    if (key == "linux") {
        return Server({"verity-server", "verity-dbtool"});
    }
    if (key == "web") {
        return Web();
    }
    return Tools(key == "tools-windows");
}

const std::vector<std::string> kKeys = {"windows", "linux", "web", "tools-windows", "tools-linux"};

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

fs::path PackInto(const Folder& folder, const std::string& key, const Files& files, const std::string& version = kVer)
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
    for (const std::string& key : kKeys) {
        SCOPED_TRACE(key);
        const Files files = StandIn(key);
        const Package& package = PackageOf(key);
        const fs::path target = PackInto(folder, key, files);
        EXPECT_EQ(tools::AsUtf8(target.filename().string()),
                  "eo-verity-" + kVer + "-" + package.name + "." + package.archive);
        EXPECT_EQ(Verify(target, package, kVer), Problems{});
        const Files got = ReadArchive(target, PackageStem(kVer, package));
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
    for (const std::string& key : kKeys) {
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
        for (const std::string& key : kKeys) {
            SCOPED_TRACE(key + " " + notice);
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
    const std::string stem = PackageStem(kVer, PackageOf("web"));
    Files copy;
    for (const Entry& entry : ReadZip(tools::ReadFile(target))) {
        copy[entry.name.substr(stem.size() + 1)] =
            entry.name.ends_with("index.html") ? entry.data + "changed" : entry.data;
    }
    copy["site/extra.js"] = "// not listed\n";
    fs::create_directories(folder.path() / "tampered");
    const fs::path tampered = folder.path() / "tampered" / target.filename();
    tools::WriteFile(tampered, WriteZip(stem, copy, kWhen));
    const Problems problems = Verify(tampered, PackageOf("web"), kVer);
    const std::string name = tools::AsUtf8(target.filename().string());
    EXPECT_TRUE(Contains(problems, name + ": site/index.html: its SHA-256 differs from MANIFEST.txt"));
    EXPECT_TRUE(Contains(problems, name + ": site/extra.js: not on the web allow-list"));
    EXPECT_TRUE(Contains(problems, name + ": site/extra.js: in the package, not in MANIFEST.txt"));
}

TEST(ReleasePack, VerifyRefusesEntriesOutsideThePackageFolder)
{
    Folder folder;
    const fs::path target = folder.path() / ("eo-verity-" + kVer + "-web.zip");
    tools::WriteFile(target, WriteZip("..", {{"escape.txt", "x"}}, kWhen));
    EXPECT_FALSE(ReleaseErrorOf([&] { Verify(target, PackageOf("web"), kVer); }).empty());
    EXPECT_FALSE(ReleaseErrorOf([&] { CheckEntry("/eo-verity/x", "eo-verity"); }).empty());
    EXPECT_FALSE(ReleaseErrorOf([&] { CheckEntry("eo-verity/../x", "eo-verity"); }).empty());
    EXPECT_FALSE(ReleaseErrorOf([&] { CheckEntry("other/x", "eo-verity"); }).empty());
    CheckEntry("./eo-verity//x", "eo-verity");
}

TEST(ReleasePack, NamesMatchAsFnmatchcase)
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
    EXPECT_EQ(Checked(web, Merged(WithoutPresets(Web()), site), kVer), Problems{});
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
    EXPECT_EQ(Checked(windows, Merged(serverFiles, fragment), kVer), Problems{});
    EXPECT_EQ(Checked(windows, serverFiles, kVer), MissingAll(serverPresets));
    EXPECT_TRUE(Contains(Checked(web, Merged(Web(), fragment), kVer),
                         "presets/0.3.29k/verity.ini.fragment: not on the web allow-list"));
    EXPECT_TRUE(Contains(Checked(windows, Merged(serverFiles, site), kVer),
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
    const Files packed = ServerFiles(layout, kVer, {});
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
        for (const auto& entry : named) {
            names.push_back(entry.first);
        }
        EXPECT_EQ(names, onDisk);
        for (const auto& [name, where] : named) {
            for (const std::string& key : shippedBy.at(where)) {
                const std::vector<std::string> required = PackageOf(key).RequiredFor(std::nullopt);
                EXPECT_NE(std::find(required.begin(), required.end(), "presets/" + v + "/" + name), required.end())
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
    EXPECT_EQ(on, (std::vector<std::string>{"npcBalloonQueue", "spellPopupGuard", "discoverSpellTarget",
                                            "fkeySpellFallback", "spellIconUntilCast"}));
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

TEST(ReleaseTools, EachToolsPackageHoldsItsOwnOSsPrograms)
{
    EXPECT_EQ(ToolProgramFiles(true),
              (std::vector<std::string>{"verity-assets.exe", "verity-soundfont.exe", "verity-egfpatch.exe"}));
    EXPECT_EQ(ToolProgramFiles(false),
              (std::vector<std::string>{"verity-assets", "verity-soundfont", "verity-egfpatch"}));
    EXPECT_EQ(PackageFile(kVer, PackageOf("tools-windows")), "eo-verity-" + kVer + "-tools-windows-x64.zip");
    EXPECT_EQ(PackageFile(kVer, PackageOf("tools-linux")), "eo-verity-" + kVer + "-tools-linux-x64.tar.gz");
    for (const bool windows : {true, false}) {
        const std::string key = windows ? "tools-windows" : "tools-linux";
        SCOPED_TRACE(key);
        const Package& package = PackageOf(key);
        EXPECT_EQ(Checked(package, StandIn(key), kVer), Problems{});
        for (const std::string& program : ToolProgramFiles(windows)) {
            EXPECT_EQ(Checked(package, Without(StandIn(key), [&](const std::string& p) { return p == program; }), kVer),
                      Problems{program + ": required and missing"});
        }
        // the other OS's programs have no place
        for (const std::string& other : ToolProgramFiles(!windows)) {
            EXPECT_TRUE(Contains(Checked(package, Merged(StandIn(key), {{other, "x"}}), kVer),
                                 other + ": not on the " + package.name + " allow-list"));
        }
        // a 1.0.0 package is complete without 1.1.0's program and start-up list
        const std::string egfpatch = windows ? "verity-egfpatch.exe" : "verity-egfpatch";
        const Files as100 = Without(
            StandIn(key), [&](const std::string& p) { return p == egfpatch || p == "startup-assets-0.3.29k.json"; });
        EXPECT_EQ(Checked(package, as100, "1.0.0"), Problems{});
        EXPECT_EQ(Sorted(Checked(package, as100, "1.1.0")),
                  Sorted(MissingAll({egfpatch, "startup-assets-0.3.29k.json"})));
    }
    const Files packed = ToolsPackageFiles(Layout(Repo()), kVer, {}, DrawnFonts(), "licence");
    for (const std::string name : {"startup-assets.json", "startup-assets-0.3.29k.json"}) {
        EXPECT_EQ(packed.at(name), tools::ReadFile(Repo() / "client" / "tools" / name));
        EXPECT_NE(tools::ParseJson(packed.at(name)).find("stages"), nullptr);
    }
    EXPECT_EQ(packed.at("LICENSE-GeneralUser-GS.txt"), "licence");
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
    root.write("build/windows-clang-release/client/tools/assets/verity-soundfont.exe", "MZ");
    root.write("build/windows-clang-release/CMakeFiles/verity-assets.exe", "not a build output");
    root.write("out/release-linux-bin/verity-soundfont", "ELF");
    const auto found = BuiltPrograms(layout, true, {"verity-soundfont.exe"});
    EXPECT_EQ(found.at("verity-soundfont.exe"),
              root.path() / "build/windows-clang-release/client/tools/assets/verity-soundfont.exe");
    const std::string windows = ReleaseErrorOf([&] { BuiltPrograms(layout, true, ToolProgramFiles(true)); });
    EXPECT_NE(windows.find("not built: verity-assets.exe, verity-egfpatch.exe ("), std::string::npos) << windows;
    const std::string linux = ReleaseErrorOf([&] { BuiltPrograms(layout, false, ToolProgramFiles(false)); });
    EXPECT_NE(linux.find("not built: verity-assets, verity-egfpatch ("), std::string::npos) << linux;
    root.write("build/windows-clang-release/tests/verity-soundfont.exe", "MZ again");
    EXPECT_NE(
        ReleaseErrorOf([&] { BuiltPrograms(layout, true, {"verity-soundfont.exe"}); }).find("built more than once"),
        std::string::npos);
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
    const std::string icon = std::string(kSite0329k) + "/icons/favicon.svg";
    EXPECT_EQ(Checked(web, Without(Web(), [&](const std::string& p) { return p == icon; }), "1.1.0"),
              Problems{icon + ": required and missing"});
    const std::string wasm = std::string(kSite0329k) + "/verity_client.wasm";
    EXPECT_TRUE(Contains(Checked(web, Merged(Web(), {{wasm, std::string("\0asm", 4)}}), "1.1.0"),
                         wasm + ": not on the web allow-list"));
}

TEST(ReleasePresets, EachPageShipsItsIconsAndManifest)
{
    const Package web = PackageOf("web");
    for (const std::string& icon : PageIcons()) {
        SCOPED_TRACE(icon);
        const std::string path = "site/" + icon;
        EXPECT_EQ(Checked(web, Without(As100(Web()), [&](const std::string& p) { return p == path; }), "1.0.0"),
                  Problems{path + ": required and missing"});
        EXPECT_TRUE(fs::is_regular_file(Repo() / "client" / "web" / icon)) << "client/web holds no " << icon;
    }
}

TEST(ReleasePresets, ThePacked0329kPageIsItsOperatorBuild)
{
    Folder build;
    Files page = {{"index.html", "<html>"},
                  {"verity_client-0.3.29k.js", "// K"},
                  {"verity_client-0.3.29k.wasm", std::string("\0asm", 4)},
                  {"verity-loader.js", "// loader"},
                  {"verity-present.js", "// present"},
                  {"verity-build.js", "self.verityTestHooks = false;\n"},
                  {"verity-site.json", R"({"client": {"version": "0.3.29k"}})"},
                  {"verity-version.json", R"({"build": "0123456789abcdef", "version": "1.1.0"})"}};
    for (const std::string& icon : PageIcons()) {
        page[icon] = "icon " + icon;
    }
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

} // namespace
} // namespace verity::release
