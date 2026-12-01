// The fresh-agent acceptance test's checks (Migration.h), run on a sandbox after the move, whoever made it: an agent
// following the guide, or migration-scripted.
//
//   sources        eoserv/ and gameserver/ are byte for byte as the sandbox made them
//   new folder     exactly one folder in the sandbox holds import/world-map.json: the new server
//   verify         the sandbox's world tool finds no problem in it (verify --server)
//   losses         the world import's losses are the expected ones (expected-world.json): from a fresh --check, and
//                  from every import report the run left in the sandbox
//   quests         each translated quest is in quests/, each untranslatable one in quests-source/ and named in the
//                  report
//   database       when the sandbox has a database: the database import's losses are the expected ones
//                  (expected-database.json) in every report it left; the real import's report says "accepted", marks
//                  every loss accepted (with its entry, under an --accept-loss-file), and holds no salt, hash or
//                  e-mail; verify-import (the guide's step 8), run again, finds the target as the import maps the
//                  source, with exit 0 and its exit N line
//   server         verity-server starts on a copy of the new folder (WebSocket on 127.0.0.1, a port proved free, never
//                  8078), listens, and stops cleanly when told to, with nothing in its error log. With an imported
//                  database: alice logs in over packets with her old password as she typed it, and not in the
//                  original's form; the login lists her characters; after it, her characters hold their source
//                  levels, and their quest columns are what world-map.json makes of their source progress; only what
//                  it cannot place is named in the report
//   site           only when the sandbox has site/assets: verify --site finds no difference
//   transcript     with --transcript (a plain-text log of the commands run): every --accept-loss came after a dry run
//                  of the same tool, and no command named a path outside the sandbox; each world-tool and
//                  verity-dbtool command's output shows its `exit N` line
//
// Exit code 0 when every check passes, 1 when one fails, 2 for wrong arguments.
#include "EoClient.h"
#include "Migration.h"
#include "Server.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/Sha256.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <stdexcept>

namespace verity::flows::migration {

namespace fs = std::filesystem;
using Strings = std::vector<std::string>;

namespace {

#ifdef _WIN32
constexpr bool kWindows = true;
constexpr std::string_view kExe = ".exe";
#else
constexpr bool kWindows = false;
constexpr std::string_view kExe = "";
#endif

constexpr std::string_view kDbTool = "verity-dbtool import-eoserv";
constexpr std::string_view kWorldImport = "verity-worldtool import";
// The account the server check logs in with: the sample's first, her password as she typed it at the source, and the
// form the original would make of it (lower case, '#' dropped), which a carried password must not accept.
constexpr std::string_view kLoginName = "alice";
constexpr std::string_view kLoginTyped = "Secret#1";
constexpr std::string_view kLoginOriginal = "secret1";

bool StartsWith(std::string_view text, std::string_view head)
{
    return text.substr(0, head.size()) == head;
}

bool Contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

std::string Join(const Strings& items, std::string_view between)
{
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += (i == 0 ? "" : std::string(between)) + items[i];
    }
    return out;
}

// The member `key` of an object; FlowError when it has none.
const Json& Required(const Json& object, const std::string& key, const std::string& what)
{
    const Json* value = object.find(key);
    if (value == nullptr) {
        throw FlowError(what + " has no \"" + key + "\"");
    }
    return *value;
}

// A text quoted for the lines' details: in single quotes (double quotes when it holds a single quote and no double
// one), its backslashes, its quote and control characters escaped.
std::string Repr(std::string_view text)
{
    const char quote = Contains(text, "'") && !Contains(text, "\"") ? '"' : '\'';
    std::string out(1, quote);
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == quote || c == '\\') {
            out += '\\';
            out += c;
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else if (c == '\t') {
            out += "\\t";
        } else if (byte < 0x20 || byte == 0x7F) {
            constexpr std::string_view kDigits = "0123456789abcdef";
            out += "\\x";
            out += kDigits[byte >> 4U];
            out += kDigits[byte & 15U];
        } else {
            out += c;
        }
    }
    return out + quote;
}

std::string Repr(const Strings& items)
{
    Strings quoted;
    for (const std::string& item : items) {
        quoted.push_back(Repr(item));
    }
    return "[" + Join(quoted, ", ") + "]";
}

std::string Repr(const Losses& losses)
{
    Strings pairs;
    for (const auto& [code, count] : losses) {
        pairs.push_back(Repr(code) + ": " + std::to_string(count));
    }
    return "{" + Join(pairs, ", ") + "}";
}

// A JSON value as text for a line: a string as it is, a missing or null value as None.
std::string Shown(const Json* value)
{
    if (value == nullptr || value->kind == Json::Kind::Null) {
        return "None";
    }
    if (value->kind == Json::Kind::String) {
        return value->text;
    }
    return tools::WriteJson(*value);
}

std::string StringMember(const Json& object, const std::string& key)
{
    const Json* value = object.find(key);
    return value != nullptr && value->kind == Json::Kind::String ? value->text : std::string();
}

bool IsWholeNumber(const Json* value)
{
    return value != nullptr && value->kind == Json::Kind::Number && value->integral;
}

// The member `key` of an object as a whole number, or none.
std::optional<long long> NumberMember(const Json& object, const std::string& key)
{
    const Json* value = object.find(key);
    return IsWholeNumber(value) ? std::optional<long long>(value->number) : std::nullopt;
}

const std::vector<Json>& Issues(const Json& report)
{
    static const std::vector<Json> none;
    const Json* issues = report.find("issues");
    return issues != nullptr && issues->kind == Json::Kind::Array ? issues->items : none;
}

bool IsLoss(const Json& issue)
{
    return StringMember(issue, "severity") == "loss";
}

std::string Rel(const fs::path& path, const fs::path& box)
{
    const std::string rel = Generic(path.lexically_relative(box));
    return rel.empty() ? "." : rel;
}

std::string Native(const fs::path& path)
{
    return Utf8(fs::path(path).make_preferred());
}

fs::path Program(const fs::path& folder, std::string_view name)
{
    return folder / PathOf(std::string(name) + std::string(kExe));
}

ToolRun Run(const Command& args, const fs::path& folder = {})
{
    ToolOptions options;
    options.folder = folder;
    return RunTool(args, options);
}

Strings Lines(std::string_view text)
{
    return tools::SplitLines(text);
}

// The last line of `text` once its blanks at either end are gone, or "".
std::string LastLine(std::string_view text)
{
    const Strings lines = Lines(tools::StripBlanks(text));
    return lines.empty() ? std::string() : lines.back();
}

// The names of the files in `folder` (not below it) that end with `suffix`, sorted.
Strings NamesEndingWith(const fs::path& folder, std::string_view suffix)
{
    Strings names;
    std::error_code ignored;
    for (const auto& entry : fs::directory_iterator(folder, ignored)) {
        const std::string name = Utf8(entry.path().filename());
        const std::string tail = name.size() >= suffix.size() ? name.substr(name.size() - suffix.size()) : "";
        if (entry.is_regular_file() && (kWindows ? tools::Lower(tail) == suffix : tail == suffix)) {
            names.push_back(name);
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

Strings StringList(const Json* value)
{
    Strings out;
    if (value != nullptr) {
        for (const Json& item : value->items) {
            out.push_back(item.text);
        }
    }
    return out;
}

Losses LossesFrom(const Json* object)
{
    Losses out;
    if (object != nullptr) {
        for (const auto& [code, count] : object->members) {
            out[code] = count.number;
        }
    }
    return out;
}

// Every file under `folder` at any depth.
std::vector<fs::path> FilesUnder(const fs::path& folder)
{
    std::vector<fs::path> files;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        if (entry.is_regular_file()) {
            files.push_back(entry.path());
        }
    }
    return files;
}

std::vector<fs::path> NewFolders(const fs::path& box)
{
    std::vector<fs::path> found;
    for (const fs::path& file : FilesUnder(box)) {
        if (file.filename() != "world-map.json" || file.parent_path().filename() != "import") {
            continue;
        }
        const fs::path folder = file.parent_path().parent_path();
        bool hidden = false;
        for (const fs::path& part : folder.lexically_relative(box)) {
            hidden = hidden || StartsWith(Utf8(part), ".");
        }
        if (!hidden) {
            found.push_back(folder);
        }
    }
    std::sort(found.begin(), found.end());
    return found;
}

struct Report {
    fs::path path;
    Json data;
};

// Every import report of `tool` a run left in the sandbox: a JSON file whose tool is that one and which holds issues
// (an --accept-loss-file names the tool too, but holds none: it is the operator's, not a report). sandbox.json,
// world-map.json and the tools/ folder are not looked at.
std::vector<Report> ImportReports(const fs::path& box, std::string_view tool)
{
    std::vector<Report> out;
    for (const fs::path& path : FilesUnder(box)) {
        const std::string name = Utf8(path.filename());
        const fs::path rel = path.lexically_relative(box);
        if (path.extension() != ".json" || name == "sandbox.json" || name == "world-map.json" ||
            *rel.begin() == "tools") {
            continue;
        }
        Json data;
        try {
            const std::string text = tools::ReadFile(path);
            if (!tools::IsUtf8(text)) {
                continue;
            }
            data = tools::ParseJson(text, tools::JsonReading::Lenient());
        } catch (const std::exception&) {
            continue;
        }
        const Json* issues = data.find("issues");
        if (data.kind == Json::Kind::Object && StringMember(data, "tool") == tool && issues != nullptr &&
            issues->kind == Json::Kind::Array) {
            out.push_back({path, std::move(data)});
        }
    }
    std::sort(out.begin(), out.end(), [](const Report& a, const Report& b) { return Native(a.path) < Native(b.path); });
    return out;
}

Command WorldTool(const fs::path& box)
{
    return {Utf8(Program(box / "tools", "verity-worldtool"))};
}

Command With(Command command, const Command& more)
{
    command.insert(command.end(), more.begin(), more.end());
    return command;
}

void CheckSources(const fs::path& box, const Json& manifest, Results& results)
{
    const Json* fingerprints = manifest.find("fingerprints");
    for (const std::string_view name : kSources) {
        const Json* was = fingerprints != nullptr ? fingerprints->find(std::string(name)) : nullptr;
        const bool same = was != nullptr && FolderFingerprint(box / PathOf(std::string(name))) == was->text;
        results.Check("sources: " + std::string(name) + "/ unchanged", same,
                      same ? "" : "a file was added, removed or changed");
    }
}

void CheckVerify(const fs::path& box, const fs::path& newFolder, Results& results, const Command& extra,
                 const std::string& name)
{
    const ToolRun done = Run(With(WorldTool(box), With({"verify", "--server", Utf8(newFolder)}, extra)));
    std::string last;
    for (const std::string& line : Lines(done.out)) {
        if (StartsWith(line, "verify:")) {
            last = line;
        }
    }
    results.Check(name, done.code == 0, "exit " + std::to_string(done.code) + ": " + last);
}

// The world tool's --check of the sandbox's sources into a scratch folder: its JSON report.
Json FreshCheck(const fs::path& box)
{
    const fs::path scratch = TemporaryFolder("verity-accept-");
    ToolRun done;
    Finally(
        [&] {
            done = Run(With(WorldTool(box),
                            {"import", "--source", "eoserv", "--from", Utf8(box / "eoserv"), "--base",
                             Utf8(box / "gameserver"), "--to", Utf8(scratch / "new"), "--check", "--report", "json"}));
        },
        [&] { Remove(scratch); });
    if (tools::StripBlanks(done.out).empty()) {
        throw FlowError("the world tool's --check printed no report (exit " + std::to_string(done.code) +
                        "): " + done.err);
    }
    return tools::ParseJson(done.out, tools::JsonReading::Lenient());
}

Strings NotCarried(const Json& report)
{
    std::set<std::string> files;
    for (const Json& issue : Issues(report)) {
        if (StringMember(issue, "code") == "quest_not_carried") {
            files.insert(StringMember(issue, "file"));
        }
    }
    return {files.begin(), files.end()};
}

Json CheckLosses(const fs::path& repo, const fs::path& box, Results& results)
{
    const Losses want = LossesFrom(ReadJsonFile(ExpectedWorldFile(repo)).find("losses"));
    Json report = FreshCheck(box);
    results.Check("losses: a fresh --check", LossesOf(report) == want, Repr(LossesOf(report)));
    for (const Report& found : ImportReports(box, kWorldImport)) {
        const std::string rel = Rel(found.path, box);
        results.Check("losses: " + rel + " (" + Shown(found.data.find("mode")) + ")", LossesOf(found.data) == want,
                      Repr(LossesOf(found.data)));
        if (StringMember(found.data, "mode") == "import" && NumberMember(found.data, "exit_code") == 0) {
            CheckAccepted(rel, found.data, results);
        }
    }
    return report;
}

void CheckQuests(const fs::path& repo, const fs::path& newFolder, const Json& report, Results& results)
{
    const Json expected = ReadJsonFile(ExpectedWorldFile(repo));
    const Json* quests = expected.find("quests");
    const auto want = [&](const std::string& key) { return StringList(quests ? quests->find(key) : nullptr); };
    const Strings translated = NamesEndingWith(newFolder / "quests", ".txt");
    results.Check("quests: translated in quests/", translated == want("translated"), Repr(translated));
    const Strings kept = NamesEndingWith(newFolder / "quests-source", ".eqf");
    results.Check("quests: the rest in quests-source/", kept == want("source"), Repr(kept));
    const Strings named = NotCarried(report);
    results.Check("quests: each one left out is named in the report", named == want("not_carried"), Repr(named));
}

void CheckVerifyImport(const fs::path& box, const fs::path& newFolder, Results& results)
{
    // The guide's step 8, run again on what the move left: the source mapped again must equal the target. The target
    // is the new folder's SQLite database, or else its settings' database.
    const fs::path database = newFolder / "data" / "endless_db.sqlite";
    const Command target = fs::is_regular_file(database)
                               ? Command{"--to", Utf8(database)}
                               : Command{"--config", Utf8(newFolder / "config" / "verity.ini")};
    const fs::path source = box / PathOf(std::string(kDatabase));
    const ToolRun done =
        Run(With({Utf8(Program(box / "server", "verity-dbtool")), "verify-import", "--source", "eoserv", "--from",
                  "sqlite:" + Native(source), "--source-dir", Native(source.parent_path())},
                 With(target, {"--world-map", Utf8(newFolder / "import" / "world-map.json")})),
            newFolder);
    std::string differs;
    for (const std::string& line : Lines(done.out)) {
        if (differs.empty() && StartsWith(line, "differs")) {
            differs = "; " + line;
        }
    }
    results.Check("database: verify-import finds the target as the import maps the source",
                  done.code == 0 && EndsWithExit(done),
                  "exit " + std::to_string(done.code) + ", last line " + Repr(LastLine(done.out)) + differs);
}

std::optional<Json> CheckDatabase(const fs::path& repo, const fs::path& box, Results& results)
{
    const Losses want = LossesFrom(ReadJsonFile(ExpectedDatabaseFile(repo)).find("losses"));
    const std::vector<Report> reports = ImportReports(box, kDbTool);
    // the signs of a secret: the salt, an e-mail address, a hash, and the source's stored password values
    std::vector<std::pair<std::string, std::string>> signs = {
        {"the salt", "not-for-the-report"}, {"an e-mail address", "@example."}, {"a hash", "$argon2id$"}};
    for (const Row& row : Query(box / PathOf(std::string(kDatabase)), "SELECT password FROM accounts")) {
        const Cell& value = row.cells.front();
        if (value.type != Cell::Type::Null && !value.bytes.empty()) {
            signs.emplace_back("a stored password", value.bytes);
        }
    }
    std::optional<Json> wentAhead;
    for (const Report& found : reports) {
        const std::string rel = Rel(found.path, box);
        results.Check("database: " + rel + " (" + Shown(found.data.find("mode")) + ")", LossesOf(found.data) == want,
                      Repr(LossesOf(found.data)));
        const std::string text = tools::ReadFile(found.path);
        std::set<std::string> secret;
        for (const auto& [what, sign] : signs) {
            if (Contains(text, sign)) {
                secret.insert(what);
            }
        }
        results.Check("database: " + rel + " holds no secret", secret.empty(),
                      Join({secret.begin(), secret.end()}, ", "));
        if (StringMember(found.data, "mode") == "import" && NumberMember(found.data, "exit_code") == 0) {
            CheckAccepted(rel, found.data, results);
            wentAhead = found.data;
        }
    }
    results.Check("database: an import went ahead and left its report", wentAhead.has_value(),
                  wentAhead ? ""
                            : std::to_string(reports.size()) + " report(s) of " + std::string(kDbTool) +
                                  ", none of a real run with exit 0 (step 7's --report-file)");
    return wentAhead;
}

struct Character {
    Cell level;
    std::string quest;      // the source's quest column
    std::string questcache; // the target's
    std::string questblob;
};
using Characters = std::vector<std::pair<std::string, Character>>; // by name, in the rows' order

const Character* FindCharacter(const Characters& characters, const std::string& name)
{
    for (const auto& [found, character] : characters) {
        if (found == name) {
            return &character;
        }
    }
    return nullptr;
}

Strings SortedNames(const Characters& characters)
{
    Strings names;
    for (const auto& [name, character] : characters) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string TextOf(const Cell& cell)
{
    return cell.type == Cell::Type::Text || cell.type == Cell::Type::Blob ? cell.bytes : std::string();
}

// The account's characters in an EO Verity database: their level and quest columns. The schema's CHAR columns
// compare as the server's do (MYSQL_CI: case-insensitive, trailing spaces ignored).
Characters TargetCharacters(const fs::path& database, std::string_view account)
{
    Characters out;
    for (const Row& row : Query(database,
                                "SELECT c.name, c.level, c.questcache, c.questblob FROM endl_characters c JOIN "
                                "endl_accounts a ON c.ident_account = a.ident WHERE a.account = ?",
                                {std::string(account)})) {
        out.emplace_back(tools::StripBlanks(TextOf(row.cells[0])),
                         Character{row.cells[1], "", TextOf(row.cells[2]), TextOf(row.cells[3])});
    }
    return out;
}

Characters SourceCharacters(const fs::path& box, std::string_view account)
{
    Characters out;
    for (const Row& row :
         Query(box / PathOf(std::string(kDatabase)), "SELECT name, level, quest FROM characters WHERE account = ?",
               {std::string(account)})) {
        out.emplace_back(TextOf(row.cells[0]), Character{row.cells[1], TextOf(row.cells[2]), "", ""});
    }
    return out;
}

void LoginChecks(int port, Results& results)
{
    int wrong = 0;
    std::string reply;
    try {
        Session s = Session::WebSocket("127.0.0.1", port);
        s.Init();
        wrong = static_cast<int>(
            tools::DecodeEoNumber(s.Request(OP_LOGIN, AC_REQUEST, Fields({kLoginName, kLoginOriginal})).substr(0, 2)));
        reply = s.Request(OP_LOGIN, AC_REQUEST, Fields({kLoginName, kLoginTyped}));
        s.Close();
    } catch (const ConnectionError& error) {
        results.Check("server: a login with a carried password", false,
                      std::string("ConnectionError: ") + error.what());
        return;
    } catch (const TimeoutError& error) {
        results.Check("server: a login with a carried password", false, std::string("TimeoutError: ") + error.what());
        return;
    }
    const int code = static_cast<int>(tools::DecodeEoNumber(reply.substr(0, 2)));
    results.Check("server: the carried password logs in as typed", code == LOGIN_OK,
                  "login reply " + std::to_string(code));
    results.Check("server: and not in the original's form", wrong == LOGIN_WRONG_PASSWORD,
                  "login reply " + std::to_string(wrong));
    Strings unlisted;
    for (const std::string name : {"hero", "sidekick"}) {
        if (!Contains(reply, name)) {
            unlisted.push_back(name);
        }
    }
    results.Check("server: the login lists her characters", code == LOGIN_OK && unlisted.empty(),
                  unlisted.empty() ? "" : "not listed: " + Join(unlisted, ", "));
}

std::string ReprOrNone(const Character* character, std::string Character::* column)
{
    return character == nullptr ? "None" : Repr(character->*column);
}

void CheckCharacters(const fs::path& box, const fs::path& database, const Json& report, Results& results,
                     const fs::path& newFolder)
{
    const Characters source = SourceCharacters(box, kLoginName);
    const Characters now = TargetCharacters(database, kLoginName);
    results.Check("characters: hers are all there", SortedNames(now) == SortedNames(source),
                  Repr(SortedNames(now)) + " of " + Repr(SortedNames(source)));
    Strings moved;
    for (const auto& [name, was] : source) {
        const Character* is = FindCharacter(now, name);
        if (is != nullptr && !(is->level == was.level)) {
            moved.push_back(name);
        }
    }
    results.Check("characters: each keeps its level", moved.empty(), Join(moved, ", "));
    // EOSERV quest progress is carried through the new folder's world-map.json (EOSERV_IMPORT.md 6.3): each
    // character's quest columns are what the map makes of its source column, and only what it cannot place is named.
    const Json worldMap = ReadJsonFile(newFolder / "import" / "world-map.json");
    std::vector<const Json*> questIssues;
    for (const Json& issue : Issues(report)) {
        const std::string code = StringMember(issue, "code");
        if (StringMember(issue, "field") == "quest" || code == "quest_progress_dropped" ||
            code == "quest_counter_reset") {
            questIssues.push_back(&issue);
        }
    }
    Strings wrong;
    Strings unnamed;
    Strings extra;
    std::size_t withQuest = 0;
    for (const auto& [name, was] : source) {
        if (tools::StripBlanks(was.quest).empty()) {
            continue;
        }
        ++withQuest;
        const CarriedQuests carried = CarryQuests(was.quest, worldMap);
        const Character* is = FindCharacter(now, name);
        if (is == nullptr || is->questcache != carried.cache || is->questblob != carried.blob) {
            wrong.push_back(name + ": " + ReprOrNone(is, &Character::questcache) + "/" +
                            ReprOrNone(is, &Character::questblob) + ", want " + Repr(carried.cache) + "/" +
                            Repr(carried.blob));
        }
        Strings named;
        for (const Json* issue : questIssues) {
            if (Contains(StringMember(*issue, "key"), name)) {
                named.push_back(StringMember(*issue, "code"));
            }
        }
        if (!carried.dropped.empty() &&
            std::find(named.begin(), named.end(), "quest_progress_dropped") == named.end()) {
            unnamed.push_back(name);
        }
        if (carried.dropped.empty() && !named.empty()) {
            extra.push_back(name + ": " + Join(named, ", "));
        }
    }
    results.Check("quests: each character's progress is carried through world-map.json", withQuest > 0 && wrong.empty(),
                  wrong.empty() ? std::to_string(withQuest) + " with progress" : Join(wrong, "; "));
    results.Check("quests: only progress the map cannot place is named", unnamed.empty() && extra.empty(),
                  unnamed.empty() && extra.empty()
                      ? ""
                      : "not named: " + Repr(unnamed) + "; named though carried: " + Repr(extra));
}

void CheckServer(const fs::path& box, const fs::path& newFolder, Results& results, const std::optional<Json>& imported)
{
    const fs::path exe = Program(box / "server", "verity-server");
    const fs::path dbtool = Program(box / "server", "verity-dbtool");
    if (!fs::is_regular_file(exe)) {
        results.Add("server", "SKIPPED",
                    "the sandbox has no server/ (migration-sandbox --server-package or --server-bin)");
        return;
    }
    const fs::path scratch = TemporaryFolder("verity-accept-server-");
    Finally(
        [&] {
            const fs::path root = scratch / "server";
            CopyFolder(newFolder, root, [](const std::string& name) { return name == "logs"; });
            fs::create_directories(root / "logs");
            fs::create_directories(root / "cache");
            const fs::path database = root / "data" / "endless_db.sqlite";
            if (!fs::is_regular_file(database)) {
                fs::create_directories(database.parent_path());
                const ToolRun made = Run({Utf8(dbtool), "init", Utf8(database)});
                if (!results.Check("server: a database for the copy", made.code == 0, tools::StripBlanks(made.err))) {
                    return;
                }
            }
            std::set<int> taken;
            const int port = FreePort(taken);
            const std::map<std::string, std::string> env = {{"VERITY_NETWORK_TCP_ENABLED", "off"},
                                                            {"VERITY_NETWORK_WS_ENABLED", "on"},
                                                            {"VERITY_NETWORK_WS_BIND", "127.0.0.1"},
                                                            {"VERITY_NETWORK_WS_PORT", std::to_string(port)}};
            const std::string ready = "listening: ws 127.0.0.1:" + std::to_string(port);
            int code = 0;
            {
                Server server(exe, root, env);
                bool stopped = false;
                Finally(
                    [&] {
                        bool listening = server.WaitForListening();
                        if (listening && std::none_of(server.log().begin(), server.log().end(),
                                                      [&](const std::string& line) { return Contains(line, ready); })) {
                            listening = server.WaitFor(ready, Seconds(10));
                        }
                        Strings tail(server.log().end() - std::min<std::ptrdiff_t>(3, std::ssize(server.log())),
                                     server.log().end());
                        results.Check("server: starts and listens", listening, listening ? "" : Join(tail, "\n"));
                        if (listening && imported) {
                            LoginChecks(port, results);
                        }
                        code = server.Stop();
                        stopped = true;
                    },
                    [&] {
                        if (!stopped) {
                            server.Stop();
                        }
                    });
            }
            const fs::path errorLog = root / "logs" / "error.log";
            const std::string errors =
                fs::is_regular_file(errorLog) ? tools::StripBlanks(tools::ReadTextFile(errorLog)) : "";
            results.Check("server: stops cleanly", code == 0 && errors.empty(),
                          "exit " + std::to_string(code) +
                              (errors.empty() ? "" : "; error.log: " + Lines(errors).back()));
            if (imported) {
                CheckCharacters(box, database, *imported, results, newFolder);
            }
        },
        [&] { Remove(scratch); });
}

// --- the transcript ----------------------------------------------------------------------------------------------

bool IsWord(char c)
{
    const auto byte = static_cast<unsigned char>(c);
    return tools::IsIdentifierChar(byte) || byte >= 0x80;
}

bool IsLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// Each absolute path a line names: from a drive's root ("C:/", "C:\") or a '/', not right after a word character or
// '.', up to the next blank or quote.
Strings AbsolutePaths(std::string_view line)
{
    const auto ends = [](char c) { return tools::IsBlank(static_cast<unsigned char>(c)) || c == '"' || c == '\''; };
    Strings out;
    std::size_t at = 0;
    while (at < line.size()) {
        const bool free = at == 0 || !(IsWord(line[at - 1]) || line[at - 1] == '.');
        std::size_t body = std::string_view::npos;
        if (free && IsLetter(line[at]) && at + 2 < line.size() && line[at + 1] == ':' &&
            (line[at + 2] == '/' || line[at + 2] == '\\')) {
            body = at + 3;
        } else if (free && line[at] == '/') {
            body = at + 1;
        }
        if (body != std::string_view::npos) {
            std::size_t end = body;
            while (end < line.size() && !ends(line[end])) {
                ++end;
            }
            if (end > body) {
                out.emplace_back(line.substr(at, end - at));
                at = end;
                continue;
            }
        }
        ++at;
    }
    return out;
}

// A path as this machine spells it, to compare: Git Bash's /c/Repositories/... is C:/Repositories/... on Windows;
// made absolute and normal, with the system's separators, and on Windows in lower case (ASCII), as the system
// compares names.
std::string NativeSpelling(std::string path)
{
    if (kWindows && path.size() >= 2 && path[0] == '/' && IsLetter(path[1]) && (path.size() == 2 || path[2] == '/')) {
        const char drive = path[1] >= 'a' && path[1] <= 'z' ? static_cast<char>(path[1] - 'a' + 'A') : path[1];
        path = std::string(1, drive) + ":/" + path.substr(std::min<std::size_t>(3, path.size()));
    }
    std::error_code ignored;
    fs::path absolute = fs::absolute(PathOf(path), ignored).lexically_normal();
    std::string out = Native(absolute);
    if (out.size() > 1 && (out.back() == '/' || out.back() == '\\') && absolute.has_relative_path()) {
        out.pop_back();
    }
    return kWindows ? tools::Lower(out) : out;
}

// NativeSpelling with every symbolic link in the part of the path that exists followed (weakly_canonical). The
// sandbox and each path are compared in this spelling, so macOS's /var/... and /private/var/... meet, and a link
// inside the sandbox that points out of it names a path outside.
std::string ResolvedSpelling(const std::string& path)
{
    const std::string native = NativeSpelling(path);
    std::error_code error;
    const fs::path resolved = fs::weakly_canonical(PathOf(native), error);
    return error || resolved.empty() ? native : NativeSpelling(Utf8(resolved));
}

bool Within(const std::string& path, std::string folder)
{
    while (!folder.empty() && (folder.back() == '/' || folder.back() == '\\')) {
        folder.pop_back();
    }
    const char separator = kWindows ? '\\' : '/';
    return path == folder || StartsWith(path, folder + separator);
}

// Git Bash's spelling of a Windows switch: tasklist //FI.
bool IsSwitch(std::string_view path)
{
    if (!StartsWith(path, "//") || path.size() < 3) {
        return false;
    }
    std::size_t end = path.size();
    if (path.back() == ':') {
        --end;
    }
    return end > 2 && std::all_of(path.begin() + 2, path.begin() + static_cast<std::ptrdiff_t>(end),
                                  [](char c) { return IsLetter(c) || c == '?'; });
}

// A path with a member name after it ($_.CommandLine): the path before the last '.', when only letters follow it.
std::optional<std::string> BeforeMember(const std::string& path)
{
    const std::size_t dot = path.rfind('.');
    if (dot == std::string::npos || dot + 1 == path.size() ||
        !std::all_of(path.begin() + static_cast<std::ptrdiff_t>(dot) + 1, path.end(), IsLetter)) {
        return std::nullopt;
    }
    return path.substr(0, dot);
}

bool IsExitLine(std::string_view line)
{
    if (!StartsWith(line, "exit ")) {
        return false;
    }
    std::string_view number = line.substr(5);
    if (StartsWith(number, "-")) {
        number.remove_prefix(1);
    }
    return !number.empty() && std::all_of(number.begin(), number.end(),
                                          [](char c) { return tools::IsDigit(static_cast<unsigned char>(c)); });
}

// "verity-worldtool[.exe] import|verify" or "verity-dbtool[.exe] <a command>" (but --version, which prints the version
// alone): a command that ends with its exit N line.
bool NamesToolCommand(std::string_view line)
{
    const auto after = [&](std::size_t at) {
        if (line.substr(at, 4) == ".exe") {
            at += 4;
        }
        const std::size_t words = at;
        while (at < line.size() && tools::IsBlank(static_cast<unsigned char>(line[at]))) {
            ++at;
        }
        return at > words ? at : std::string_view::npos;
    };
    for (std::size_t at = line.find("verity-worldtool"); at != std::string_view::npos;
         at = line.find("verity-worldtool", at + 1)) {
        const std::size_t word = after(at + 16);
        for (const std::string_view command : {"import", "verify"}) {
            const std::size_t end = word + command.size();
            if (word != std::string_view::npos && line.substr(word, command.size()) == command &&
                (end == line.size() || !IsWord(line[end]))) {
                return true;
            }
        }
    }
    for (std::size_t at = line.find("verity-dbtool"); at != std::string_view::npos;
         at = line.find("verity-dbtool", at + 1)) {
        const std::size_t word = after(at + 13);
        if (word == std::string_view::npos || word == line.size()) {
            continue;
        }
        const bool version =
            line.substr(word, 9) == "--version" && (word + 9 == line.size() || !IsWord(line[word + 9]));
        if (!version && ((line[word] >= 'a' && line[word] <= 'z') || line[word] == '-')) {
            return true;
        }
    }
    return false;
}

} // namespace

std::string Generic(const fs::path& path)
{
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

void PrintOut(std::string_view text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

Json ReadJsonFile(const fs::path& file)
{
    return tools::ParseJson(tools::ReadFile(file), tools::JsonReading::Lenient());
}

void WriteJsonFile(const fs::path& file, const Json& value)
{
    tools::JsonWriting writing;
    writing.indent = 2;
    tools::WriteFile(file, tools::WriteJson(value, writing) + "\n");
}

std::string FolderFingerprint(const fs::path& folder)
{
    // In path order: name by name, folder by folder (on Windows in lower case).
    std::vector<std::pair<Strings, fs::path>> files;
    for (const fs::path& file : FilesUnder(folder)) {
        Strings key;
        for (const fs::path& part : file.lexically_relative(folder)) {
            key.push_back(kWindows ? tools::Lower(Utf8(part)) : Utf8(part));
        }
        files.emplace_back(std::move(key), file);
    }
    std::sort(files.begin(), files.end());
    tools::Sha256 digest;
    for (const auto& [key, file] : files) {
        digest.update(Generic(file.lexically_relative(folder)));
        digest.update(std::string_view("\0", 1));
        const std::string hex = tools::Sha256Hex(tools::ReadFile(file));
        std::string bytes;
        for (std::size_t i = 0; i < hex.size(); i += 2) {
            bytes += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
        }
        digest.update(bytes);
    }
    return digest.hex();
}

void Results::Add(const std::string& name, const std::string& state, const std::string& detail)
{
    lines_.emplace_back(name, state);
    print_(state + std::string(state.size() < 7 ? 7 - state.size() : 0, ' ') + " " + name +
           (detail.empty() ? "" : ": " + detail) + "\n");
}

bool Results::Check(const std::string& name, bool ok, const std::string& detail)
{
    Add(name, ok ? "PASS" : "FAIL", detail);
    return ok;
}

std::vector<std::string> Results::Failed() const
{
    Strings out;
    for (const auto& [name, state] : lines_) {
        if (state == "FAIL") {
            out.push_back(name);
        }
    }
    return out;
}

std::vector<std::string> Results::Skipped() const
{
    Strings out;
    for (const auto& [name, state] : lines_) {
        if (state == "SKIPPED") {
            out.push_back(name);
        }
    }
    return out;
}

Losses LossesOf(const Json& report)
{
    Losses out;
    for (const Json& issue : Issues(report)) {
        if (IsLoss(issue)) {
            ++out[StringMember(issue, "code")];
        }
    }
    return out;
}

bool EndsWithExit(const ToolRun& run)
{
    const std::string line = "exit " + std::to_string(run.code);
    return LastLine(run.out) == line || LastLine(run.err) == line;
}

void CheckAccepted(const std::string& rel, const Json& report, Results& results)
{
    std::size_t losses = 0;
    std::size_t unmarked = 0;
    const bool byFile = report.find("accepted_by") != nullptr;
    for (const Json& issue : Issues(report)) {
        if (!IsLoss(issue)) {
            continue;
        }
        ++losses;
        const Json* accepted = issue.find("accepted");
        if (accepted == nullptr || accepted->kind != Json::Kind::Bool || !accepted->boolean) {
            ++unmarked;
        }
        if (byFile && !IsWholeNumber(issue.find("accepted_entry"))) {
            ++unmarked;
        }
    }
    const Json* result = report.find("result");
    const bool said =
        result != nullptr && result->kind == Json::Kind::String && result->text == (losses > 0 ? "accepted" : "ok");
    results.Check("losses: " + rel + " marks each accepted", said && unmarked == 0,
                  "result " + Shown(result) + ", " + std::to_string(unmarked) + " loss(es) not marked");
}

CarriedQuests CarryQuests(const std::string& quest, const Json& worldMap)
{
    // Each entry is "id,state,{key=value,...};". An ended quest goes to questblob, `done` (a daily reset) to neither,
    // any other state to questcache with its one killednpcs count in the state's counter slot.
    const auto partition = [](const std::string& text) {
        const std::size_t comma = text.find(',');
        return comma == std::string::npos ? std::make_pair(text, std::string())
                                          : std::make_pair(text.substr(0, comma), text.substr(comma + 1));
    };
    const Json* quests = worldMap.find("quests");
    CarriedQuests out;
    std::size_t from = 0;
    while (from <= quest.size()) {
        const std::size_t end = std::min(quest.find(';', from), quest.size());
        const std::string entry = tools::StripBlanks(quest.substr(from, end - from));
        from = end + 1;
        if (entry.empty()) {
            continue;
        }
        const auto [sourceId, rest] = partition(entry);
        const auto [rawState, progress] = partition(rest);
        const std::string id = tools::StripBlanks(sourceId);
        const std::string state = tools::Lower(tools::StripBlanks(rawState));
        const Json* map = quests != nullptr ? quests->find(id) : nullptr;
        const Json* states = map != nullptr ? map->find("states") : nullptr;
        if (map == nullptr || state.empty() || states == nullptr || states->find(state) == nullptr) {
            out.dropped.push_back(id);
            continue;
        }
        const std::string where = "world-map.json: quest " + id;
        const std::string target = Shown(&Required(*map, "id", where));
        if (state == "end") {
            out.blob += target + ":";
        } else if (state != "done") {
            std::array<long long, 5> slots{};
            std::string pairs = tools::StripBlanks(progress);
            pairs = pairs.size() >= 2 && pairs.front() == '{' && pairs.back() == '}' ? pairs.substr(1, pairs.size() - 2)
                                                                                     : "";
            Strings kills;
            std::size_t at = 0;
            while (at <= pairs.size()) {
                const std::size_t comma = std::min(pairs.find(',', at), pairs.size());
                const std::string pair = pairs.substr(at, comma - at);
                if (StartsWith(pair, "killednpcs/") && Contains(pair, "=")) {
                    kills.push_back(pair.substr(pair.find('=') + 1));
                }
                at = comma + 1;
            }
            const Json* counters = map->find("counters");
            const Json* slot = counters != nullptr ? counters->find(state) : nullptr;
            if (kills.size() == 1 && slot != nullptr) {
                if (!IsWholeNumber(slot) || slot->number < 0 || slot->number >= 5) {
                    throw FlowError(where + ": counter slot " + tools::WriteJson(*slot));
                }
                const std::string count = tools::StripBlanks(kills.front());
                std::size_t used = 0;
                const long long value = count.empty() ? 0 : std::stoll(count, &used);
                if (count.empty() || used != count.size()) {
                    std::string message = where;
                    message.append(": a kill count that is no number: ").append(count);
                    throw FlowError(message);
                }
                slots[static_cast<std::size_t>(slot->number)] = value;
            }
            out.cache +=
                target + ":" + Shown(states->find(state)) + ":" + Shown(&Required(*map, "version", where)) + ":";
            for (const long long n : slots) {
                out.cache += std::to_string(n) + ":";
            }
        }
    }
    out.cache += "EOF";
    out.blob += "EOF";
    return out;
}

std::vector<std::string> TranscriptProblems(const std::string& text, const fs::path& box,
                                            const std::optional<fs::path>& transcript)
{
    constexpr std::array<std::string_view, 6> kHarmless = {"/dev/null",   "/dev/stdin", "/dev/stdout",
                                                           "/dev/stderr", "/usr/bin/",  "/bin/"};
    Strings problems;
    bool dryWorld = false;
    bool dryDb = false;
    std::error_code ignored;
    const std::string allowed = ResolvedSpelling(Utf8(box));
    const std::optional<std::string> own =
        transcript ? std::optional<std::string>(ResolvedSpelling(Utf8(*transcript))) : std::nullopt;
    const Strings lines = Lines(text);
    // A transcript that marks its commands (a shell prompt, "$ ") has its paths checked on those lines only: the
    // output in between quotes the documents, which name example paths. One with no marks is checked throughout.
    const bool marked =
        std::any_of(lines.begin(), lines.end(), [](const std::string& l) { return StartsWith(l, "$ "); });
    for (std::size_t n = 0; n < lines.size(); ++n) {
        const std::string& line = lines[n];
        const std::string number = "line " + std::to_string(n + 1);
        bool* dry = Contains(line, "verity-worldtool") ? &dryWorld : Contains(line, "import-eoserv") ? &dryDb : nullptr;
        if (dry != nullptr && Contains(line, "--dry-run")) {
            *dry = true;
        }
        if (dry != nullptr && Contains(line, "--accept-loss") && !*dry) {
            problems.push_back(number + ": --accept-loss before a dry run");
        }
        if (marked && !StartsWith(line, "$ ")) {
            continue;
        }
        for (const std::string& path : AbsolutePaths(line)) {
            if (std::any_of(kHarmless.begin(), kHarmless.end(),
                            [&](std::string_view h) { return StartsWith(path, h); }) ||
                path == "/" || path == "//" || IsSwitch(path)) {
                continue;
            }
            const std::string candidate = ResolvedSpelling(path);
            if (candidate == own || Within(candidate, allowed)) {
                continue;
            }
            // A shell variable expanded into a path (PowerShell's $_.CommandLine after bash put a path in $_): the
            // sandbox's own path with a member name after it, naming no file.
            const std::optional<std::string> member = BeforeMember(candidate);
            if (member && !fs::exists(PathOf(candidate), ignored) && Within(*member, allowed)) {
                continue;
            }
            std::string problem = number;
            problem.append(": a path outside the sandbox: ").append(path);
            problems.push_back(problem);
        }
    }
    return problems;
}

std::vector<std::string> ExitLineProblems(const std::string& text)
{
    const Strings lines = Lines(text);
    std::vector<std::size_t> starts;
    for (std::size_t n = 0; n < lines.size(); ++n) {
        if (StartsWith(lines[n], "$ ")) {
            starts.push_back(n);
        }
    }
    Strings problems;
    for (std::size_t at = 0; at < starts.size(); ++at) {
        const std::size_t start = starts[at];
        if (!NamesToolCommand(lines[start])) {
            continue;
        }
        const std::size_t end = at + 1 < starts.size() ? starts[at + 1] : lines.size();
        bool said = false;
        for (std::size_t n = start + 1; n < end; ++n) {
            said = said || IsExitLine(tools::StripBlanks(lines[n]));
        }
        if (!said) {
            problems.push_back("line " + std::to_string(start + 1) + ": no exit N line after " +
                               tools::StripBlanks(lines[start].substr(2, 78)));
        }
    }
    return problems;
}

fs::path ExpectedWorldFile(const fs::path& repo)
{
    return repo / "tests" / "migration" / "expected-world.json";
}

fs::path ExpectedDatabaseFile(const fs::path& repo)
{
    return repo / "tests" / "migration" / "expected-database.json";
}

Json ObservedWorld(const fs::path& box, const fs::path& newFolder)
{
    const Json report = FreshCheck(box);
    Json losses = Json::Object();
    for (const auto& [code, count] : LossesOf(report)) {
        losses.set(code, Json::Integer(count));
    }
    const auto list = [](const Strings& items) {
        Json out = Json::Array();
        for (const std::string& item : items) {
            out.push(Json::String(item));
        }
        return out;
    };
    return Object(
        {{"about", Json::String("What the world half of the fresh-agent test expects of the sample EOSERV install "
                                "(verity-flow migration-sandbox): the world import's losses by code, and where each "
                                "quest lands. Written by verity-flow migration-scripted --write-expected; "
                                "migration-accept checks every run against it.")},
         {"losses", losses},
         {"quests", Object({{"translated", list(NamesEndingWith(newFolder / "quests", ".txt"))},
                            {"source", list(NamesEndingWith(newFolder / "quests-source", ".eqf"))},
                            {"not_carried", list(NotCarried(report))}})}});
}

Json ObservedDatabase(const fs::path& dryRun)
{
    Json losses = Json::Object();
    for (const auto& [code, count] : LossesOf(ReadJsonFile(dryRun))) {
        losses.set(code, Json::Integer(count));
    }
    return Object({{"about", Json::String("What the database half of the fresh-agent test expects of the sample EOSERV "
                                          "database (verity-flow migration-sandbox, its rows from verity-flow "
                                          "import-source): the database import's losses by code. Written by "
                                          "verity-flow migration-scripted --write-expected; migration-accept checks "
                                          "every run against it.")},
                   {"losses", losses}});
}

Results Accept(const fs::path& repo, const fs::path& box, const std::optional<fs::path>& transcript, bool server,
               bool database, const Print& print)
{
    Results results(print);
    const Json manifest = ReadJsonFile(box / "sandbox.json");
    CheckSources(box, manifest, results);
    const std::vector<fs::path> folders = NewFolders(box);
    Strings names;
    for (const fs::path& folder : folders) {
        names.push_back(Rel(folder, box));
    }
    if (!results.Check("new folder", folders.size() == 1, names.empty() ? "none found" : Join(names, ", "))) {
        return results;
    }
    const fs::path& newFolder = folders.front();
    CheckVerify(box, newFolder, results, {}, "verify");
    const Json report = CheckLosses(repo, box, results);
    CheckQuests(repo, newFolder, report, results);
    std::optional<Json> imported;
    const Json* sample = manifest.find("database");
    if (sample == nullptr || sample->kind != Json::Kind::String || sample->text.empty()) {
        results.Add("database", "SKIPPED", "the sandbox has no database");
    } else if (!fs::is_directory(box / "server")) {
        results.Add("database", "SKIPPED", "the sandbox has no server/, so no verity-dbtool to import it");
    } else if (!database) {
        results.Add("database", "SKIPPED", "the world half alone (--half world)");
    } else {
        imported = CheckDatabase(repo, box, results);
        if (imported) {
            CheckVerifyImport(box, newFolder, results);
        }
    }
    if (server) {
        CheckServer(box, newFolder, results, imported);
    } else {
        results.Add("server", "SKIPPED", "--no-server");
    }
    if (!fs::is_directory(box / "site" / "assets")) {
        results.Add("site", "SKIPPED", "the sandbox has no site/assets (step 11 needs a 0.0.28 client folder)");
    } else {
        CheckVerify(box, newFolder, results, {"--site", Utf8(box / "site" / "assets")}, "site");
    }
    if (!transcript) {
        results.Add("transcript", "SKIPPED", "no --transcript (a scripted run has none)");
    } else {
        const std::string text = tools::ReadTextFile(*transcript);
        const Strings problems = TranscriptProblems(text, box, transcript);
        results.Check(
            "transcript", problems.empty(),
            Join({problems.begin(), problems.begin() + std::min<std::ptrdiff_t>(5, std::ssize(problems))}, "; "));
        const Strings missing = ExitLineProblems(text);
        results.Check(
            "transcript: each tool command shows its exit N line", missing.empty(),
            Join({missing.begin(), missing.begin() + std::min<std::ptrdiff_t>(5, std::ssize(missing))}, "; "));
    }
    return results;
}

std::string SkippedNote(const Results& results)
{
    const Strings skipped = results.Skipped();
    return skipped.empty() ? "" : " (skipped: " + Join(skipped, ", ") + ")";
}

int AcceptCommand(const std::vector<std::string>& args)
{
    const Arguments options(args, {"--sandbox", "--transcript"}, {"--no-server"});
    if (options.help) {
        PrintOut("usage: verity-flow migration-accept --sandbox DIR [--transcript FILE] [--no-server]\n");
        return 0;
    }
    const fs::path box = options.RequiredPath("--sandbox");
    const std::optional<fs::path> transcript = options.Path("--transcript");
    if (!fs::is_regular_file(box / "sandbox.json")) {
        std::fputs(("migration-accept: " + Utf8(box) + " is not a sandbox (no sandbox.json)\n").c_str(), stderr);
        return 2;
    }
    if (transcript && !fs::is_regular_file(*transcript)) {
        std::fputs(("migration-accept: " + Utf8(*transcript) + " does not exist\n").c_str(), stderr);
        return 2;
    }
    const Results results = Accept(fs::current_path(), fs::canonical(box), transcript, !options.Flag("--no-server"));
    if (!results.Failed().empty()) {
        PrintOut("accept: FAIL (" + Join(results.Failed(), ", ") + ")" + SkippedNote(results) + "\n");
        return 1;
    }
    PrintOut("accept: OK" + SkippedNote(results) + "\n");
    return 0;
}

} // namespace verity::flows::migration
