// The fresh-agent acceptance test's sandbox (Migration.h): the release's tools and server, a sample EOSERV install, a
// stand-in 0.0.28 GameServer folder, and the documents an agent may read. Nothing in it comes from the licensed game
// data: the world is the world tool's test fixtures (tests/tools/cpp/world_fixture.h), the database import-source's
// synthetic rows.
//
//   DIR/AGENTS.md, DIR/docs/   the only instructions: the migration guide and the documents it links to
//   DIR/eoserv/                the sample EOSERV install: its world, and database.sdb, its SQLite database (the
//                              import tests' eoserv-0.7.0 source, its passwords made with the install's own
//                              PasswordSalt)
//   DIR/gameserver/            the stand-in 0.0.28 GameServer folder, with a config/verity.ini whose WebSocket
//                              listener is on 127.0.0.1 and a port proved free when the sandbox was made, and no TCP
//                              listener: a server started in the sandbox never listens beyond this machine
//   DIR/tools/                 the tools package (unpacked from --tools-package, or the same files: the programs from
//                              --tools-bin, a build folder such as build/windows-clang-release, and the rest from this
//                              checkout)
//   DIR/server/                the server package (unpacked from --server-package, or the two programs from
//                              --server-bin and the package's other files from this checkout); left out when neither
//                              is given
//   DIR/sandbox.json           for the checks: what the sandbox holds and the sources' fingerprints
//
// Exit code 0 when the sandbox is made, 1 when it cannot be, 2 for wrong arguments.
#include "ImportSource.h"
#include "Migration.h"
#include "world_fixture.h"

#include "Archive.h"

#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <set>

namespace verity::flows::migration {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr std::string_view kExe = ".exe";
#else
constexpr std::string_view kExe = "";
#endif

constexpr int kFormat = 1;
// The documents an agent may read: the guide, what it links to, and AGENTS.md.
constexpr std::array<std::string_view, 4> kDocs = {"docs/MIGRATING_FROM_EOSERV.md", "docs/OPERATING.md",
                                                   "docs/server/EOSERV_IMPORT.md", "docs/server/CONFIG.md"};
constexpr std::array<std::string_view, 2> kToolsFromCheckout = {"startup-assets.json", "startup-assets-0.3.29k.json"};
// The tools package's programs (tools/release: kToolPrograms), found in the --tools-bin build.
constexpr std::array<std::string_view, 4> kToolPrograms = {"verity-worldtool", "verity-assets", "verity-soundfont",
                                                           "verity-egfpatch"};
// The source database's accounts and the passwords their players type (ImportSource.cpp, kPasswords): the sandbox
// stores each as EOSERV does under the install's own salt.
constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kPasswords = {
    {{"alice", "Secret#1"}, {"bob", "hunter22"}, {"carol", "Pa55word"}, {"dave", "dave1234"}, {"erin", "x(y)z=w"}}};
constexpr std::string_view kSchema = "eoserv-0.7.0";

fs::path Path(std::string_view rel)
{
    return PathOf(std::string(rel));
}

void Copy(const fs::path& from, const fs::path& to)
{
    fs::create_directories(to.parent_path());
    tools::CopyFileOver(from, to);
}

// A release package's files, without its top folder (eo-verity-VERSION-NAME/).
void Unpack(const fs::path& archive, const fs::path& into)
{
    if (archive.extension() != ".zip") {
        throw FlowError(Utf8(archive) + ": only the .zip packages are unpacked here");
    }
    for (const release::Entry& entry : release::ReadZip(tools::ReadFile(archive))) {
        const fs::path name = PathOf(entry.name);
        std::vector<fs::path> parts(name.begin(), name.end());
        if (entry.kind != release::Entry::Kind::File || parts.size() < 2 ||
            std::find(parts.begin(), parts.end(), "..") != parts.end()) {
            continue;
        }
        fs::path target = into;
        for (std::size_t i = 1; i < parts.size(); ++i) {
            target /= parts[i];
        }
        fs::create_directories(target.parent_path());
        tools::WriteFile(target, entry.data);
    }
}

// The one program `name` (.exe on Windows) under the build folder, outside CMakeFiles/.
fs::path Built(const fs::path& build, std::string_view name)
{
    const std::string exe = std::string(name) + std::string(kExe);
    std::vector<fs::path> found;
    for (auto it = fs::recursive_directory_iterator(build); it != fs::recursive_directory_iterator(); ++it) {
        if (it->is_directory() && it->path().filename() == "CMakeFiles") {
            it.disable_recursion_pending();
        } else if (it->is_regular_file() && Utf8(it->path().filename()) == exe) {
            found.push_back(it->path());
        }
    }
    if (found.size() != 1) {
        throw FlowError(exe + ": " + (found.empty() ? "not built" : "built more than once") + " in " + Utf8(build));
    }
    return found.front();
}

void ToolsFromCheckout(const fs::path& repo, const fs::path& into, const fs::path& build)
{
    for (const std::string_view name : kToolsFromCheckout) {
        Copy(repo / "client" / "tools" / Path(name), into / Path(name));
    }
    for (const std::string_view name : kToolPrograms) {
        const fs::path program = Built(build, name);
        Copy(program, into / program.filename());
    }
    Copy(repo / "docs" / "MIGRATING_FROM_EOSERV.md", into / "MIGRATING_FROM_EOSERV.md");
    Copy(repo / "VERSION", into / "VERSION");
}

void ServerFromBuild(const fs::path& repo, const fs::path& binaries, const fs::path& into)
{
    for (const std::string_view name : {"verity-server", "verity-dbtool"}) {
        const fs::path program = Path(std::string(name) + std::string(kExe));
        Copy(binaries / program, into / program);
    }
    Copy(repo / "server" / "config" / "verity.example.ini", into / "config" / "verity.example.ini");
    for (const std::string_view schema : {"schema.sqlite.sql", "schema.mysql.sql"}) {
        Copy(repo / "server" / "sql" / Path(schema), into / "sql" / Path(schema));
    }
    Copy(repo / "docs" / "MIGRATING_FROM_EOSERV.md", into / "MIGRATING_FROM_EOSERV.md");
}

// The value of "PasswordSalt = ..." in the first of the install's INI files (in path order) that sets it.
std::string PasswordSalt(const fs::path& eoserv)
{
    std::vector<fs::path> inis;
    for (const auto& entry : fs::recursive_directory_iterator(eoserv)) {
        if (entry.is_regular_file() && entry.path().extension() == ".ini") {
            inis.push_back(entry.path());
        }
    }
    std::sort(inis.begin(), inis.end());
    for (const fs::path& ini : inis) {
        for (const std::string& line : tools::SplitLines(tools::ReadTextFile(ini))) {
            constexpr std::string_view kKey = "PasswordSalt";
            if (line.compare(0, kKey.size(), kKey) != 0) {
                continue;
            }
            const std::string rest = tools::StripBlanks(std::string_view(line).substr(kKey.size()));
            if (!rest.empty() && rest.front() == '=') {
                return tools::StripBlanks(std::string_view(rest).substr(1));
            }
        }
    }
    throw FlowError(Utf8(eoserv) + ": no PasswordSalt in its settings");
}

// The sample install's database: the import tests' source rows, each password as EOSERV stores it under this
// install's own PasswordSalt (its config/server.ini), so the import reads the salt where an operator's server keeps
// it.
void MakeDatabase(const fs::path& repo, const fs::path& eoserv)
{
    const std::string salt = PasswordSalt(eoserv);
    const fs::path path = eoserv / "database.sdb";
    importsource::Build(repo, path, kSchema);
    Database db(path, Database::Mode::ReadWrite);
    for (const auto& [name, password] : kPasswords) {
        db.Rows("UPDATE accounts SET password = ? WHERE username = ?",
                {importsource::EoservValue(name, password, salt), std::string(name)}); // World::LoginCheck
    }
}

// The stand-in GameServer folder's settings: loopback only, the port proved free, argon2id as the import needs.
std::string SandboxIni(int port)
{
    return "; The sandbox's settings (verity-flow migration-sandbox): the game listens on this machine only.\n"
           "[network]\ntcp_enabled = off\nws_enabled = on\nws_bind = 127.0.0.1\nws_port = " +
           std::to_string(port) +
           "\nws_path = /\nforbid_ports = 8078\n"
           "[database]\nbackend = sqlite\nsqlite_path = ./data/endless_db.sqlite\n"
           "[security]\npassword_hash = argon2id\n";
}

} // namespace

void WriteFixtureWorlds(const fs::path& repo, const fs::path& folder)
{
    try {
        worldfixture::MakeEoserv(folder / "eoserv", "eoserv", repo / "tests" / "fixtures" / "import" / "quests");
        worldfixture::MakeBase(folder / "base");
    } catch (const std::exception& error) {
        throw FlowError(std::string("the world fixtures: ") + error.what());
    }
}

Json MakeSandbox(const fs::path& repo, const fs::path& out, const SandboxOptions& options)
{
    // a folder with anything in it, or a file where the folder goes
    if (fs::exists(out) && (!fs::is_directory(out) || fs::directory_iterator(out) != fs::directory_iterator())) {
        throw FlowError(Utf8(out) + " is not empty");
    }
    fs::create_directories(out);
    Copy(repo / "AGENTS.md", out / "AGENTS.md");
    for (const std::string_view rel : kDocs) {
        Copy(repo / Path(rel), out / Path(rel));
    }
    const fs::path worlds = TemporaryFolder("verity-sandbox-worlds-");
    Finally(
        [&] {
            WriteFixtureWorlds(repo, worlds);
            CopyFolder(worlds / "eoserv", out / "eoserv", [](const std::string&) { return false; });
            CopyFolder(worlds / "base", out / "gameserver", [](const std::string&) { return false; });
        },
        [&] { Remove(worlds); });
    MakeDatabase(repo, out / "eoserv");
    std::set<int> taken;
    const int port = FreePort(taken); // never the author's ports
    tools::WriteFile(out / "gameserver" / "config" / "verity.ini", SandboxIni(port));
    fs::create_directories(out / "tools");
    if (options.toolsPackage) {
        Unpack(*options.toolsPackage, out / "tools");
    } else if (options.toolsBin.has_value()) {
        ToolsFromCheckout(repo, out / "tools", *options.toolsBin);
    } else {
        throw std::invalid_argument("one of --tools-package and --tools-bin is required");
    }
    if (options.serverPackage || options.serverBin) {
        fs::create_directories(out / "server");
        if (options.serverPackage) {
            Unpack(*options.serverPackage, out / "server");
        } else {
            ServerFromBuild(repo, *options.serverBin, out / "server");
        }
    }
    Json fingerprints = Json::Object();
    for (const std::string_view name : kSources) {
        fingerprints.set(std::string(name), Json::String(FolderFingerprint(out / Path(name))));
    }
    const Json manifest = Object({
        {"format", Json::Integer(kFormat)},
        {"source", Json::String("eoserv")},
        {"tools", Json::String(options.toolsPackage ? "package" : "checkout")},
        {"server", options.serverPackage ? Json::String("package")
                   : options.serverBin   ? Json::String("build")
                                         : Json::Null()},
        {"port", Json::Integer(port)},
        {"database", Json::String(std::string(kDatabase))},
        {"fingerprints", fingerprints},
    });
    WriteJsonFile(out / "sandbox.json", manifest);
    return manifest;
}

int SandboxCommand(const std::vector<std::string>& args)
{
    const Arguments options(args, {"--out", "--tools-package", "--tools-bin", "--server-package", "--server-bin"}, {});
    if (options.help) {
        PrintOut("usage: verity-flow migration-sandbox --out DIR (--tools-package ZIP | --tools-bin BUILD)\n"
                 "                                     [--server-package ZIP | --server-bin DIR]\n"
                 "Run from the repository's root. --tools-bin is a build folder holding the tools package's programs "
                 "(build/windows-clang-release); --server-bin one holding verity-server and verity-dbtool.\n");
        return 0;
    }
    SandboxOptions sandbox{options.Path("--tools-package"), options.Path("--tools-bin"),
                           options.Path("--server-package"), options.Path("--server-bin")};
    if (sandbox.toolsPackage.has_value() == sandbox.toolsBin.has_value()) {
        throw std::invalid_argument("one of --tools-package and --tools-bin is required");
    }
    if (sandbox.serverPackage && sandbox.serverBin) {
        throw std::invalid_argument("--server-package and --server-bin do not go together");
    }
    const fs::path out = options.RequiredPath("--out");
    for (const auto& path : {sandbox.toolsPackage, sandbox.toolsBin, sandbox.serverPackage, sandbox.serverBin}) {
        if (path && !fs::exists(*path)) {
            std::fputs(("migration-sandbox: " + Utf8(*path) + " does not exist\n").c_str(), stderr);
            return 2;
        }
    }
    const fs::path repo = fs::current_path();
    if (!fs::is_directory(repo / "tests" / "migration")) {
        throw FlowError("no tests/migration here: run from the repository's root");
    }
    const Json manifest = MakeSandbox(repo, out, sandbox);
    const Json* server = manifest.find("server");
    PrintOut("sandbox: " + Utf8(out) + " (tools from the " + manifest.find("tools")->text +
             ", server: " + (server->kind == Json::Kind::String ? server->text : "none") +
             ", database: " + manifest.find("database")->text + ", WebSocket port " +
             std::to_string(manifest.find("port")->number) + ")\n");
    return 0;
}

} // namespace verity::flows::migration
