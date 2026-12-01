#include "EvalOrder.h"

#include "Arguments.h"

#include "verity/tools/Json.h"
#include "verity/tools/Process.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace verity::clientdev::evalorder {

namespace fs = std::filesystem;

namespace {

constexpr const char* kProbe = R"(int f(int a, int b) { return a - b; }
int random(int n);
struct S { int n = 0; int Next() { return ++n; } };
int probe(int i, int* a, S& s)
{
    i = i++;
    a[i] = i++;
    int j = f(i++, i);
    int k = f(random(3), random(4));
    return j + k + f(s.Next(), s.Next());
}
)";
const std::set<int>& ProbeClang()
{
    static const std::set<int> probeClang = {6, 7, 8};
    return probeClang;
}
const std::set<int>& ProbeGcc()
{
    static const std::set<int> probeGcc = {6, 7, 8};
    return probeGcc;
}
const std::set<int>& ProbeQuery()
{
    static const std::set<int> probeQuery = {9, 10};
    return probeQuery;
}

// Members named like getters that change state: they stay in the query.
const std::vector<std::string>& StatefulGetters()
{
    static const std::vector<std::string> statefulGetters = {
        "IsActionDelayElapsed", "CanAct",           "IsRequestDelayDone",
        "IsFullRedrawPending",  "CountDrawError",   "ReadPost",
        "CancelDrag",           "CancelCast",       "CancelPath",
        "GetTotalWeight",       "ReadHeader",       "ReadMapChecksum",
        "ReadMapName",          "ReadSlotValue",    "GetType",
        "GetGraphic",           "GetSubItemGraphic"};
    return statefulGetters;
}
constexpr const char* kGetterPattern = "::(Get|Is|Has|Can|Read|data|size|begin|end|c_str|Count|Length|SubString|ToInt|"
                                       "Pos|Trim|LowerCase|UpperCase|operator)[A-Za-z_]*$";

// Reviewed query matches (unit, the start of the matched line's text): each operand is a pure function of its
// arguments, so the order cannot change the result. Client::DeobfuscateString (Packetcontrols.cpp) reads only its
// argument.
const std::vector<std::pair<std::string, std::string>>& ReviewedSites()
{
    static const std::vector<std::pair<std::string, std::string>> reviewedSites = {
        {"Packetproces.cpp",
         "MainForm->animation->interface_controller->chat->AddLocalMessage(ChatIcon_Lookup, CHAT_COLOR_DEFAULT,"},
        {"Sys_keyboard.cpp", "String played_text = IntToStr(hours) +"},
        {"Sys_keyboard.cpp", "MainForm->animation->interface_controller->chat->AddLocalMessage(ChatIcon_Lookup,"},
        {"Sys_keyboard.cpp", "MainForm->net_client->DeobfuscateString("},
    };
    return reviewedSites;
}

#ifdef _WIN32
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif

std::string Text(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::string Native(fs::path path)
{
    return Text(path.make_preferred());
}

std::string Env(const tools::Environment& env, const std::string& name, const std::string& otherwise)
{
    const auto found = env.find(name);
    return found == env.end() || found->second.empty() ? otherwise : found->second;
}

// The output of a command (stdout and stderr), whatever its exit code.
std::string Output(const std::vector<std::string>& command, const fs::path& folder,
                   const std::optional<std::string>& line = {})
{
    tools::RunOptions options;
    options.folder = folder;
    options.windowsCommandLine = line;
    return tools::CaptureProcess(command, options).output;
}

std::string Lower(std::string text)
{
    return tools::Lower(std::move(text));
}

std::string Basename(const std::string& path)
{
    const std::size_t slash = path.find_last_of(kWindows ? "\\/" : "/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

std::size_t DigitsEnd(std::string_view text, std::size_t at)
{
    while (at < text.size() && IsDigit(text[at])) {
        ++at;
    }
    return at;
}

// A diagnostic line's "<file>(<line>,<col>)" or "<file>:<line>:": the file name and the line.
std::optional<std::pair<std::string, int>> Location(std::string_view line)
{
    const auto inName = [](char c) { return c != '\\' && c != '/' && c != ':'; };
    for (std::size_t start = 0; start < line.size(); ++start) {
        if (!inName(line[start]) || (start > 0 && inName(line[start - 1]))) {
            continue;
        }
        std::size_t run = start;
        while (run < line.size() && inName(line[run])) {
            ++run;
        }
        // the longest name before "(" or ":" that is followed by digits and "," or ":"
        for (std::size_t k = std::min(run, line.size() - 1); k > start; --k) {
            if (line[k] != '(' && line[k] != ':') {
                continue;
            }
            const std::size_t end = DigitsEnd(line, k + 1);
            if (end > k + 1 && end < line.size() && (line[end] == ',' || line[end] == ':')) {
                return std::make_pair(std::string(line.substr(start, k - start)),
                                      std::stoi(std::string(line.substr(k + 1, end - k - 1))));
            }
        }
    }
    return std::nullopt;
}

std::set<int> LinesOf(const std::string& text, const std::string& marker, const std::string& source)
{
    const std::string base = Lower(Basename(source));
    std::set<int> found;
    for (const std::string& line : tools::SplitLines(text)) {
        if (line.find(marker) == std::string::npos) {
            continue;
        }
        if (const auto at = Location(line); at && Lower(at->first) == base) {
            found.insert(at->second);
        }
    }
    return found;
}

std::string Sorted(const std::set<int>& lines)
{
    std::string out = "[";
    for (const int line : lines) {
        out += (out.size() > 1 ? ", " : "") + std::to_string(line);
    }
    return out + "]";
}

bool Contains(const std::set<int>& got, const std::set<int>& want)
{
    return std::includes(got.begin(), got.end(), want.begin(), want.end());
}

struct Entry {
    std::string directory;
    std::string file;
    std::string head;   // the compile command before " -c -- ", without its output and dependency flags
    std::string source; // after it
};

class Audit {
public:
    explicit Audit(const fs::path& repo) : repo_(fs::absolute(repo)), env_(tools::CurrentEnvironment())
    {
        game_ = repo_ / "client" / "game";
        build_ = repo_ / "build" / "client-native-debug";
        llvm_ = Env(env_, "VERITY_LLVM", "C:/Tools/llvm-23.1.5");
        gxx_ = Env(env_, "VERITY_GXX", "C:/SysGCC/mingw32/bin/g++.exe");
        ninja_ = Env(env_, "VERITY_NINJA", "ninja");
    }

    std::vector<Entry> gameCommands() const
    {
        tools::RunOptions options;
        options.folder = build_;
        tools::ProcessOutput compdb;
        try {
            compdb = tools::CaptureProcess({ninja_, "-t", "compdb"}, options);
        } catch (const std::runtime_error& error) {
            compdb = {1, error.what()};
        }
        if (compdb.code != 0) {
            throw std::runtime_error("ninja -t compdb failed in " + Native(build_) +
                                     " (build the native client first):\n" + compdb.output);
        }
        const auto slashes = [](std::string text) {
            std::replace(text.begin(), text.end(), '\\', '/');
            return text;
        };
        const std::string game = slashes(Native(game_));
        std::vector<Entry> entries;
        for (const tools::JsonValue& item : tools::ParseJson(compdb.output, tools::JsonReading::Lenient()).items) {
            const auto member = [&](const char* name) {
                const tools::JsonValue* value = item.find(name);
                return value != nullptr ? value->text : std::string();
            };
            const std::string command = member("command");
            const std::string file = member("file");
            if (command.empty() || !slashes(file).starts_with(game) || !file.ends_with(".cpp")) {
                continue;
            }
            const std::size_t split = command.find(" -c -- ");
            const std::string head = command.substr(0, split);
            const std::string source = split == std::string::npos ? std::string() : command.substr(split + 7);
            std::string kept;
            bool first = true;
            for (std::size_t from = 0;;) {
                const std::size_t space = head.find(' ', from);
                const std::string part =
                    head.substr(from, space == std::string::npos ? std::string::npos : space - from);
                if (!part.starts_with("/Fo") && !part.starts_with("/Fd") && !part.starts_with("/showIncludes")) {
                    kept += (first ? "" : " ") + part;
                    first = false;
                }
                if (space == std::string::npos) {
                    break;
                }
                from = space + 1;
            }
            entries.push_back({member("directory"), file, kept, source});
        }
        return entries;
    }

    std::vector<std::string> clang(const std::vector<Entry>& entries, const std::string& probe) const
    {
        const auto scan = [&](const std::string& head, const std::string& source, const std::string& standard) {
            std::string command = head;
            for (std::size_t at = command.find("-std:c++20"); at != std::string::npos;
                 at = command.find("-std:c++20", at + standard.size())) {
                command.replace(at, 10, standard);
            }
            command += " /clang:-fsyntax-only -Wunsequenced -- " + source;
            std::vector<std::string> words;
            if (!kWindows) {
                for (std::size_t from = 0;;) {
                    const std::size_t space = command.find(' ', from);
                    words.push_back(
                        command.substr(from, space == std::string::npos ? std::string::npos : space - from));
                    if (space == std::string::npos) {
                        break;
                    }
                    from = space + 1;
                }
            } else {
                words.push_back(command.substr(0, command.find(' ')));
            }
            const std::string out = Output(words, repo_, kWindows ? std::optional<std::string>(command) : std::nullopt);
            return LinesOf(out, "[-Wunsequenced]", source);
        };
        if (entries.empty()) {
            throw std::runtime_error("no game unit in the compile commands");
        }
        for (const std::string standard : {"-std:c++20", "-std:c++14"}) {
            const std::set<int> got = scan(entries[0].head, probe, standard);
            const std::set<int> want = standard == "-std:c++14" ? ProbeClang() : std::set<int>{8};
            if (!Contains(got, want)) {
                throw std::runtime_error("clang probe (" + standard + "): expected lines " + Sorted(want) + ", got " +
                                         Sorted(got));
            }
        }
        std::vector<std::string> findings;
        for (const Entry& entry : entries) {
            for (const std::string standard : {"-std:c++20", "-std:c++14"}) {
                for (const int line : scan(entry.head, entry.source, standard)) {
                    findings.push_back("clang " + standard + ": " + Basename(entry.source) + ":" +
                                       std::to_string(line));
                }
            }
        }
        return findings;
    }

    std::vector<std::string> gcc(const std::string& probe) const
    {
        if (!fs::exists(fs::path(gxx_))) {
            std::printf("gcc: %s not found; stage skipped\n", gxx_.c_str());
            return {};
        }
        std::vector<std::string> includes;
        for (const char* folder : {"client/game", "platform/legacy", "compat/core/vcl", "compat/core/vcl/posix",
                                   "compat/core/include", "platform/include"}) {
            includes.insert(includes.end(), {"-I", Native(repo_ / folder)});
        }
        const std::vector<std::string> base = {gxx_,      "-fsyntax-only", "-std=gnu++20",     "-fsigned-char",
                                               "-fwrapv", "-fpermissive",  "-Wsequence-point", "-Winit-self"};
        const std::vector<std::string> prelude = {"-include",
                                                  Native(repo_ / "compat" / "core" / "vcl" / "legacy_prelude.h")};
        const auto scan = [&](const std::string& source, const std::vector<std::string>& mode, bool withPrelude) {
            std::vector<std::string> command = base;
            command.insert(command.end(), mode.begin(), mode.end());
            if (withPrelude) {
                command.insert(command.end(), prelude.begin(), prelude.end());
                command.insert(command.end(), includes.begin(), includes.end());
            }
            command.push_back(source);
            const std::string out = Output(command, repo_);
            std::set<int> lines = LinesOf(out, "[-Wsequence-point]", source);
            lines.merge(LinesOf(out, "[-Winit-self]", source));
            return lines;
        };
        const std::vector<std::vector<std::string>> modes = {{}, {"-fstrong-eval-order=none"}};
        for (const auto& mode : modes) {
            const std::set<int> got = scan(probe, mode, false);
            if (!Contains(got, ProbeGcc())) {
                throw std::runtime_error("gcc probe [" + (mode.empty() ? std::string() : "'" + mode[0] + "'") +
                                         "]: expected lines " + Sorted(ProbeGcc()) + ", got " + Sorted(got));
            }
        }
        std::vector<std::string> units;
        for (const auto& item : fs::directory_iterator(game_)) {
            const std::string name = Text(item.path().filename());
            if (name.ends_with(".cpp")) {
                units.push_back(name);
            }
        }
        std::sort(units.begin(), units.end());
        std::vector<std::string> findings;
        for (const std::string& unit : units) {
            for (const auto& mode : modes) {
                for (const int line : scan(Native(game_ / unit), mode, true)) {
                    findings.push_back("gcc " + (mode.empty() ? std::string("c++20") : mode[0]) + ": " + unit + ":" +
                                       std::to_string(line));
                }
            }
        }
        return findings;
    }

    std::vector<std::string> query(const std::vector<Entry>& entries, const std::string& probe,
                                   const fs::path& work) const
    {
        const fs::path queryFile = work / "query.txt";
        tools::WriteFile(queryFile, QueryText());
        tools::JsonValue database = tools::JsonValue::Array();
        const auto add = [&](const std::string& directory, const std::string& command, const std::string& file) {
            tools::JsonValue item = tools::JsonValue::Object();
            item.set("directory", tools::JsonValue::String(directory));
            item.set("command", tools::JsonValue::String(command));
            item.set("file", tools::JsonValue::String(file));
            database.push(std::move(item));
        };
        for (const Entry& entry : entries) {
            add(entry.directory, entry.head + " -c -- " + entry.source, entry.file);
        }
        add(entries.at(0).directory, entries[0].head + " -c -- " + probe, probe);
        tools::WriteFile(work / "compile_commands.json", tools::WriteJson(database));
        const std::string tool = Native(fs::path(llvm_) / "bin" / (kWindows ? "clang-query.exe" : "clang-query"));
        const auto scan = [&](const std::string& source) {
            const std::vector<std::string> lines =
                tools::SplitLines(Output({tool, "-p", Native(work), "-f", Native(queryFile), source}, repo_));
            std::set<std::pair<int, std::string>> hits;
            for (std::size_t i = 0; i < lines.size(); ++i) {
                if (lines[i].find("\"root\" binds here") == std::string::npos) {
                    continue;
                }
                std::string text;
                if (i + 1 < lines.size() && lines[i + 1].find('|') != std::string::npos) {
                    text = tools::StripBlanks(lines[i + 1].substr(lines[i + 1].find('|') + 1));
                }
                hits.emplace(QueryLine(lines[i]), text);
            }
            return hits;
        };
        std::set<int> got;
        for (const auto& [number, text] : scan(probe)) {
            got.insert(number);
        }
        if (!Contains(got, ProbeQuery())) {
            throw std::runtime_error("query probe: expected lines " + Sorted(ProbeQuery()) + ", got " + Sorted(got));
        }
        std::vector<std::string> findings;
        for (const Entry& entry : entries) {
            const std::string unit = Basename(entry.source);
            for (const auto& [number, text] : scan(entry.source)) {
                const bool reviewed =
                    std::any_of(ReviewedSites().begin(), ReviewedSites().end(),
                                [&](const auto& site) { return unit == site.first && text.starts_with(site.second); });
                std::string finding = reviewed ? "query (reviewed): " : "query: ";
                finding.append(unit).append(":").append(std::to_string(number)).append(": ").append(text);
                findings.push_back(finding);
            }
        }
        return findings;
    }

private:
    // The line a "root binds here" note names: "(<line>,<col>)" or ":<line>:<col>:", whichever comes first; else 0.
    static int QueryLine(std::string_view line)
    {
        for (std::size_t at = 0; at < line.size(); ++at) {
            if (line[at] == '(') {
                const std::size_t a = DigitsEnd(line, at + 1);
                const std::size_t b = a < line.size() && line[a] == ',' ? DigitsEnd(line, a + 1) : a;
                if (a > at + 1 && b > a + 1 && b < line.size() && line[b] == ')') {
                    return std::stoi(std::string(line.substr(at + 1, a - at - 1)));
                }
            } else if (line[at] == ':') {
                const std::size_t a = DigitsEnd(line, at + 1);
                const std::size_t b = a < line.size() && line[a] == ':' ? DigitsEnd(line, a + 1) : a;
                if (a > at + 1 && b > a + 1 && b < line.size() && line[b] == ':') {
                    return std::stoi(std::string(line.substr(at + 1, a - at - 1)));
                }
            }
        }
        return 0;
    }

    fs::path repo_;
    tools::Environment env_;
    fs::path game_;
    fs::path build_;
    std::string llvm_;
    std::string gxx_;
    std::string ninja_;
};

fs::path NewWorkFolder()
{
    std::random_device random;
    for (int attempt = 0; attempt < 100; ++attempt) {
        const fs::path folder = fs::temp_directory_path() / ("verity-eval-order-" + std::to_string(random()));
        if (fs::create_directory(folder)) {
            return folder;
        }
    }
    throw std::runtime_error("cannot make a temporary folder");
}

} // namespace

std::string QueryText(int maxArguments)
{
    std::string stateful;
    for (const std::string& name : StatefulGetters()) {
        stateful += (stateful.empty() ? "\"" : ", \"") + name + "\"";
    }
    const std::string member =
        std::string("cxxMemberCallExpr(unless(callee(cxxMethodDecl(isConst()))), ") +
        "unless(callee(cxxMethodDecl(matchesName(\"" + kGetterPattern + "\"), unless(hasAnyName(" + stateful +
        "))))), unless(callee(cxxMethodDecl(hasAnyName(\"SubString\", \"Length\", \"c_str\", \"ToInt\", \"Pos\", "
        "\"IsEmpty\", \"operator[]\", \"Trim\", \"LowerCase\", \"UpperCase\")))))";
    const std::vector<std::string> effects = {
        R"(callExpr(callee(functionDecl(hasAnyName("random", "rand", "Random")))))",
        R"(unaryOperator(hasAnyOperatorName("++", "--")))", "binaryOperator(isAssignmentOperator())",
        "cxxOperatorCallExpr(isAssignmentOperator())", member};
    std::string se = "expr(anyOf(";
    for (std::size_t i = 0; i < effects.size(); ++i) {
        se += (i > 0 ? ", " : "") + effects[i];
    }
    for (const std::string& effect : effects) {
        se += ", hasDescendant(" + effect + ")";
    }
    se += "))";
    std::string pairs;
    for (int a = 0; a < maxArguments; ++a) {
        for (int b = a + 1; b < maxArguments; ++b) {
            pairs += (pairs.empty() ? "" : ", ") + std::string("allOf(hasArgument(") + std::to_string(a) +
                     ", se), hasArgument(" + std::to_string(b) + ", se))";
        }
    }
    return "set output diag\nlet se " + se + "\nmatch callExpr(isExpansionInMainFile(), anyOf(" + pairs + "))\n" +
           R"(match binaryOperator(isExpansionInMainFile(), unless(hasAnyOperatorName("&&", "||", ",")), )" +
           "hasLHS(se), hasRHS(se))\n" + R"(match cxxOperatorCallExpr(isExpansionInMainFile(), )" +
           R"(unless(hasAnyOverloadedOperatorName("&&", "||", ",", "=")), hasArgument(0, se), hasArgument(1, se)))" +
           "\n";
}

int Command(const std::vector<std::string>& args, const fs::path& repo)
{
    const Arguments parsed(args, {{"--only", true}}, 0);
    std::set<std::string> stages;
    const std::string only = parsed.value("--only").value_or("clang,gcc,query");
    for (std::size_t from = 0;;) {
        const std::size_t comma = only.find(',', from);
        stages.insert(only.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
        if (comma == std::string::npos) {
            break;
        }
        from = comma + 1;
    }
    const Audit audit(repo);
    const std::vector<Entry> entries = audit.gameCommands();
    std::printf("%zu game units\n", entries.size());
    std::fflush(stdout);
    std::vector<std::string> findings;
    const fs::path work = NewWorkFolder();
    class Removed {
    public:
        explicit Removed(fs::path folder) : folder_(std::move(folder)) {}
        Removed(const Removed&) = delete;
        Removed& operator=(const Removed&) = delete;
        Removed(Removed&&) = delete;
        Removed& operator=(Removed&&) = delete;
        ~Removed()
        {
            try {
                std::error_code ignored;
                fs::remove_all(folder_, ignored);
            } catch (const std::exception&) { // NOLINT(bugprone-empty-catch): a folder left behind is only clutter
            }
        }

    private:
        fs::path folder_;
    } removed{work};
    const std::string probe = Native(work / "probe.cpp");
    tools::WriteFile(probe, kProbe);
    const auto append = [&](std::vector<std::string> more) {
        findings.insert(findings.end(), more.begin(), more.end());
    };
    if (stages.contains("clang")) {
        append(audit.clang(entries, probe));
    }
    if (stages.contains("gcc")) {
        append(audit.gcc(probe));
    }
    if (stages.contains("query")) {
        append(audit.query(entries, probe, work));
    }
    std::size_t open = 0;
    for (const std::string& finding : findings) {
        std::printf("%s\n", finding.c_str());
        open += finding.find("(reviewed)") == std::string::npos ? 1U : 0U;
    }
    std::printf("EVAL ORDER %s: %zu findings, %zu not reviewed\n", open == 0 ? "ok" : "FAIL", findings.size(), open);
    return open == 0 ? 0 : 1;
}

} // namespace verity::clientdev::evalorder
