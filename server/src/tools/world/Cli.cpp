#include "tools/world/Cli.h"

#include "tools/world/Files.h"
#include "tools/world/ImportRun.h"
#include "tools/world/Report.h"

#include <algorithm>
#include <map>
#include <optional>
#include <regex>
#include <stdexcept>

namespace verity::tools::world {

namespace {

class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// One option of a command: a flag, or one that takes a value (from `choices` when it has any).
struct Option {
    const char* name;
    bool value;
    std::vector<std::string> choices;
};

const std::vector<Option>& importOptions()
{
    static const std::vector<Option> options = {
        {"--source", true, {"eoserv", "etheos", "reoserv"}},
        {"--from", true, {}},
        {"--base", true, {}},
        {"--to", true, {}},
        {"--quests", true, {"translate", "skip"}},
        {"--write-config", false, {}},
        {"--write-port", false, {}},
        {"--check", false, {}},
        {"--dry-run", false, {}},
        {"--report", true, {"json"}},
        {"--report-file", true, {}},
        {"--accept-loss", false, {}},
        {"--accept-loss-file", true, {}},
        {"--work-dir", true, {}},
    };
    return options;
}
const std::vector<Option>& verifyOptions()
{
    static const std::vector<Option> options = {
        {"--server", true, {}},
        {"--site", true, {}},
    };
    return options;
}

// An argument that is a value, not an option: it does not start with '-', or it is "-", a negative number or holds a
// space (an option's name never does), so a mistyped `--to --check` is refused rather than taken as a folder.
bool isValue(const std::string& arg)
{
    static const std::regex negative("-[0-9]+|-[0-9]*\\.[0-9]+");
    return arg.empty() || arg[0] != '-' || arg == "-" || std::regex_match(arg, negative) ||
           arg.find(' ') != std::string::npos;
}

std::string joined(const std::vector<std::string>& items)
{
    std::string out;
    for (const std::string& item : items) {
        out += out.empty() ? "" : ", ";
        out += item;
    }
    return out;
}

// What the command's options were given: each value as last given, and each flag given.
// NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map() allocating its sentinel can throw here
struct Given {
    std::map<std::string, std::string> values;
    std::vector<std::string> flags;

    bool has(const std::string& name) const
    {
        return values.count(name) != 0 || std::find(flags.begin(), flags.end(), name) != flags.end();
    }
    std::optional<std::string> value(const std::string& name) const
    {
        const auto at = values.find(name);
        return at == values.end() ? std::nullopt : std::optional<std::string>(at->second);
    }
};

// Reads the arguments after the command: whole option names, "--name VALUE" or "--name=VALUE", the last of a
// repeated option winning. Returns nullopt for --help.
std::optional<Given> readOptions(const std::vector<std::string>& args, const std::vector<Option>& options)
{
    Given given;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "-h" || arg == "--help") {
            return std::nullopt;
        }
        if (arg == "--") { // the end of the options: the tool takes no other argument
            if (i + 1 < args.size()) {
                throw UsageError("unrecognized arguments: " + args[i + 1]);
            }
            break;
        }
        const std::size_t equals = arg.rfind("--", 0) == 0 ? arg.find('=') : std::string::npos;
        const std::string name = arg.substr(0, equals);
        const auto option =
            std::find_if(options.begin(), options.end(), [&](const Option& o) { return name == o.name; });
        if (option == options.end()) {
            throw UsageError("unrecognized arguments: " + arg);
        }
        if (!option->value) {
            if (equals != std::string::npos) {
                throw UsageError("argument " + name + ": ignored explicit argument '" + arg.substr(equals + 1) + "'");
            }
            given.flags.push_back(name);
            continue;
        }
        std::string value;
        if (equals != std::string::npos) {
            value = arg.substr(equals + 1);
        } else if (i + 1 < args.size() && isValue(args[i + 1])) {
            value = args[++i];
        } else {
            throw UsageError("argument " + name + ": expected one argument");
        }
        if (!option->choices.empty() &&
            std::find(option->choices.begin(), option->choices.end(), value) == option->choices.end()) {
            std::string problem = "argument ";
            problem.append(name).append(": invalid choice: '").append(value).append("' (choose from ");
            problem.append(joined(option->choices)).append(")");
            throw UsageError(problem);
        }
        given.values[name] = value;
    }
    return given;
}

void require(const Given& given, const std::vector<std::string>& names)
{
    std::vector<std::string> missing;
    for (const std::string& name : names) {
        if (!given.has(name)) {
            missing.push_back(name);
        }
    }
    if (!missing.empty()) {
        throw UsageError("the following arguments are required: " + joined(missing));
    }
}

// The value of an option require() has checked for.
std::string requiredValue(const Given& given, const std::string& name)
{
    const std::optional<std::string> value = given.value(name);
    if (!value) {
        throw UsageError("the following arguments are required: " + name);
    }
    return *value;
}

std::filesystem::path requiredPath(const Given& given, const std::string& name)
{
    return PathFromUtf8(requiredValue(given, name));
}

// An optional path: given empty (--site "" from a script's unset variable), it is not given.
std::optional<std::filesystem::path> optionalPathOf(const Given& given, const std::string& name)
{
    const std::optional<std::string> value = given.value(name);
    return value && !value->empty() ? std::optional<std::filesystem::path>(PathFromUtf8(*value)) : std::nullopt;
}

int runImport(const Given& given, const std::string& version, std::ostream& out, std::ostream& err)
{
    require(given, {"--source", "--from", "--base", "--to"});
    if (given.has("--check") && given.has("--dry-run")) {
        throw UsageError("argument --dry-run: not allowed with argument --check");
    }
    ImportArgs run;
    run.source = requiredValue(given, "--source");
    run.from = requiredPath(given, "--from");
    run.base = requiredPath(given, "--base");
    run.to = requiredPath(given, "--to");
    run.quests = given.value("--quests").value_or("translate");
    run.writeConfig = given.has("--write-config");
    run.writePort = given.has("--write-port");
    run.check = given.has("--check");
    run.dryRun = given.has("--dry-run");
    run.reportJson = given.has("--report");
    run.reportFile = optionalPathOf(given, "--report-file");
    run.workDir = optionalPathOf(given, "--work-dir");
    run.acceptLoss = given.has("--accept-loss");
    run.acceptLossFile = optionalPathOf(given, "--accept-loss-file");
    run.version = version;
    return RunImport(run, out, err);
}

int runVerify(const Given& given, std::ostream& out, std::ostream& err)
{
    require(given, {"--server"});
    VerifyArgs run;
    run.server = requiredPath(given, "--server");
    run.site = optionalPathOf(given, "--site");
    return RunVerify(run, out, err);
}

} // namespace

std::string WorldToolUsage()
{
    return "usage: verity-worldtool import --source eoserv|etheos|reoserv --from SOURCE_DIR --base GAMESERVER_DIR\n"
           "                              --to NEW_DIR [--quests translate|skip] [--write-config [--write-port]]\n"
           "                              [--check | --dry-run] [--report json] [--report-file FILE]\n"
           "                              [--work-dir DIR] [--accept-loss | --accept-loss-file FILE]\n"
           "       verity-worldtool verify --server DIR [--site ASSETS_DIR]\n"
           "       verity-worldtool --version\n"
           "\n"
           "import moves an EOSERV, etheos or REOSERV world (pubs, maps, shops, skills, drops, homes, news, quests)\n"
           "into a new 0.0.28 GameServer folder: --to, which must be missing or empty, becomes a copy of --base with\n"
           "the converted world laid over it, plus import/world-map.json (for verity-dbtool import-eoserv),\n"
           "import/server.ini.proposed and client-overlay/ (for the site: verity-assets --overlay). It never writes\n"
           "into the source.\n"
           "  --quests translate   (the default) each quest the original's engine can run replaces the base's\n"
           "                       quests; the rest, and every approximate one, are copied to quests-source/\n"
           "  --quests skip        quests/ stays as --base has it; every source quest goes to quests-source/\n"
           "  --write-config       write the proposed keys into config/server.ini, all but port\n"
           "  --write-port         with --write-config, write the source's port too\n"
           "  --check              read and convert, and write nothing\n"
           "  --dry-run            also write the whole result to a scratch folder (in --work-dir, else beside\n"
           "                       --report-file, else beside --to), verify it and remove it\n"
           "  --report json        the report on standard output, the summary on standard error\n"
           "  --report-file FILE   the report in FILE as well, readable by its owner only\n"
           "  --accept-loss        go ahead with every loss the report lists\n"
           "  --accept-loss-file FILE\n"
           "                       go ahead only with the losses FILE lists (the format verity-dbtool reads:\n"
           "                       docs/server/accept-loss.schema.json); any other stops the run with exit 3\n"
           "\n"
           "verify checks a server folder as the original reads it: the client pubs' parts, each server pub, each\n"
           "map's magic, each quest the import translated, and the site overlay in it. With --site it also compares\n"
           "the site's assets folder (pub/ and maps/) with the server's client pubs and maps, byte for byte.\n"
           "\n"
           "Exit codes: 0 done, 1 a runtime failure (or verify found a problem), 2 wrong arguments, 3 losses not\n"
           "accepted, 4 --to is not empty, 5 the source is not one this tool reads. Every command ends with\n"
           "\"exit N\". The design and every issue code: docs/server/EOSERV_IMPORT.md.\n";
}

int WorldTool(const std::vector<std::string>& args, const std::string& version, std::ostream& out, std::ostream& err)
{
    try {
        if (args.size() == 1 && args[0] == "--version") {
            out << "verity-worldtool " << version << "\n";
            return kExitOk;
        }
        if (!args.empty() && (args[0] == "-h" || args[0] == "--help")) {
            out << WorldToolUsage();
            return kExitOk;
        }
        if (args.empty()) {
            throw UsageError("the following arguments are required: command");
        }
        const bool import = args[0] == "import";
        if (!import && args[0] != "verify") {
            throw UsageError("argument command: invalid choice: '" + args[0] + "' (choose from import, verify)");
        }
        const std::optional<Given> given = readOptions(args, import ? importOptions() : verifyOptions());
        if (!given) {
            out << WorldToolUsage();
            return kExitOk;
        }
        return import ? runImport(*given, version, out, err) : runVerify(*given, out, err);
    } catch (const UsageError& error) {
        err << "verity-worldtool: " << error.what() << "\nexit " << kExitArguments << "\n";
        return kExitArguments;
    }
}

} // namespace verity::tools::world
