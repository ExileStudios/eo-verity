// verity-worldtool (docs/server/EOSERV_IMPORT.md 8.3, 10.2), the built program run as an operator runs it on the
// EOSERV fixture world: the INI files as EOSERV reads them, the pub re-split, the report's issues and exit codes, the
// new folder, the proposed settings, verify, and the client overlay a site is built with (verify --site).
#include "world_program.h"

#include "verity/tools/OwnerOnlyFile.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <sstream>

namespace {

using namespace verity::worldprogram;

std::string ReadFixtureGolden(const std::string& name)
{
    return ReadBytes(fs::path(VERITY_SOURCE_DIR) / "tests" / "fixtures" / "import" / "world" / name);
}

bool Contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

// EOSERV's Config::Read and util::tdparse, one line form at a time, as the settings the import proposes show them (a
// value through server.ini.proposed, a key through config_not_carried's list).
class ConfigTest : public ProgramTest {
protected:
    std::pair<std::map<std::string, std::string>, std::vector<std::string>>
    Config(const std::vector<std::pair<std::string, std::string>>& files)
    {
        Source();
        for (const auto& [rel, text] : files) {
            Write(rel, text);
        }
        const ImportRun run = RunImport({"--accept-loss"});
        EXPECT_EQ(run.code, 0) << run.err;
        std::vector<std::string> lost;
        for (const Json& issue : Issues(run.Report(), "config_not_carried")) {
            if (issue["file"].Str() == "config.ini") {
                for (const std::string& key : issue["lost"].Strings()) {
                    lost.push_back(key);
                }
            }
        }
        return {Proposed(), lost};
    }
};

TEST_F(ConfigTest, LineForms)
{
    auto [proposed, lost] = Config({{"config.ini", "  # a comment\n\nno equals sign\nServerName=value\n"
                                                   "  MaxPlayers   =   12  \nEmpty =\nServerName = x\\ty\\\\z\\q\n"
                                                   "Eq = a=b\r\nINCLUDE = ./config/files.ini\n"}});
    EXPECT_EQ(proposed["servername"], "x\ty\\z\\q"); // the later line wins; \t and \\ read as EOSERV reads them
    EXPECT_EQ(proposed["maxplayers"], "12");         // spaces round the key and the value are trimmed
    EXPECT_EQ(lost, (std::vector<std::string>{"Empty", "Eq"})); // an empty value is a value; the key ends at the =
}

TEST_F(ConfigTest, Includes)
{
    auto [proposed, lost] = Config({{"config.ini", "MaxPlayers = 1\nINCLUDE = ./sub/one.ini\n"
                                                   "INCLUDE_NOWARN = ./sub/missing.ini\nMaxConnections = 3\n"
                                                   "INCLUDE = ./config/files.ini\n"},
                                    {"sub/one.ini", "MaxPlayers = 2\nPort = 2\n"}});
    EXPECT_EQ(proposed["maxplayers"], "2");
    EXPECT_EQ(proposed["port"], "2");
    EXPECT_EQ(proposed["maxconnections"], "3");
    fs::remove_all(to);
    Write("config.ini", "REQUIRE = ./nowhere.ini\n");
    const ImportRun run = RunImport({"--accept-loss"});
    EXPECT_EQ(run.code, 5);
    EXPECT_TRUE(Contains(run.err, "nowhere.ini: cannot read it")) << run.err;
}

TEST_F(ConfigTest, ALongLineIsReadInPieces)
{
    auto [proposed, lost] =
        Config({{"config.ini", "INCLUDE = ./config/files.ini\nServerName = " + std::string(5000, 'x') + "\n"}});
    EXPECT_EQ(proposed["servername"].size(), 4095 - std::string_view("ServerName = ").size());
}

TEST_F(ConfigTest, Numbers)
{
    // util::tdparse's units, then static_cast<int> (toward zero), through the settings read as numbers.
    auto [proposed, lost] = Config({{"config.ini", "INCLUDE = ./config/files.ini\nPort = 1k\nMaxPlayers = 5m\n"
                                                   "MaxConnections = 1h30m\nStartMap =  3 \nStartX = 2.9\n"
                                                   "StartY = -2.9\nJailMap = abc\nJailX = -2.5\nJailY = 250ms\n"}});
    std::vector<std::string> values;
    for (const char* key :
         {"port", "maxplayers", "maxconnections", "startmap", "startx", "starty", "jailmap", "jailx", "jaily"}) {
        values.push_back(proposed[key]);
    }
    EXPECT_EQ(values, (std::vector<std::string>{"1000", "300", "5400", "3", "2", "-2", "0", "-2", "0"}));
}

class PubTest : public ProgramTest {};

TEST_F(PubTest, ResplitIntoTheClientsParts)
{
    Source();
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    const std::string part1 = Read("pub/dat001.eif");
    const std::string part2 = Read("pub/dat002.eif");
    EXPECT_FALSE(Exists("pub/dat003.eif"));
    const std::string source = ReadBytes(src / "data" / "pub" / "dat001.eif");
    EXPECT_EQ(part1.substr(0, 10), source.substr(0, 10)); // the header (rid, count, version) in every part
    EXPECT_EQ(part2.substr(0, 10), source.substr(0, 10));
    EXPECT_EQ(part1.substr(10) + part2.substr(10), source.substr(10)); // the records, joined again, are the source's
    const Pub joined("eif", to / "pub");
    EXPECT_EQ(joined.records.size(), static_cast<std::size_t>(fx::kItems));
    EXPECT_EQ(joined.partsRead.size(), 2u);
    EXPECT_EQ(VerifyProblems(to), std::vector<std::string>{}); // the server's own rule for the parts, among verify's
    EXPECT_EQ(Counts(run.Report(), "eif"), (std::array<std::int64_t, 3>{1000, 1000, 0}));
}

TEST_F(PubTest, SourceInPartsAndTheEofRecord)
{
    Source();
    const Pub enf("enf", src / "data" / "pub");
    EXPECT_EQ(enf.partsRead.size(), 3u); // written five a part
    std::vector<std::string> names;
    std::vector<std::string> expected;
    names.reserve(enf.records.size());
    for (std::size_t i = 0; i < enf.records.size(); ++i) {
        names.push_back(enf.NameOf(i));
    }
    for (const fx::NpcSpec& npc : fx::Npcs()) {
        expected.emplace_back(npc.name);
    }
    EXPECT_EQ(names, expected);
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Counts(run.Report(), "enf"), (std::array<std::int64_t, 3>{14, 14, 0})); // all three parts read
    const Pub ecf("ecf", to / "pub");
    ASSERT_FALSE(ecf.records.empty());
    EXPECT_EQ(ecf.NameOf(ecf.records.size() - 1), "eof"); // kept: the header's count decides
    const verity::tools::JsonValue golden = ParseJson(ReadFixtureGolden("world-map.json"));
    EXPECT_EQ(Json(&golden)["pub_counts"]["ecf"].Int(), 3); // the game's classes, without it
}

TEST_F(PubTest, Classes250APart)
{
    Source();
    std::vector<std::string> classes;
    classes.reserve(600);
    for (int i = 0; i < 600; ++i) {
        classes.push_back(fx::Record("ecf", "C" + std::to_string(i)));
    }
    fx::WritePub(src / "data" / "pub", "dat001.ecf", "ecf", classes);
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    const fs::path pub = to / "pub";
    std::vector<std::size_t> counts;
    for (const int part : {1, 2, 3}) {
        counts.push_back(RecordsIn("ecf", pub / PartName("ecf", part)));
    }
    EXPECT_EQ(counts, (std::vector<std::size_t>{250, 250, 100}));
    EXPECT_FALSE(fs::exists(pub / PartName("ecf", 4)));
    EXPECT_EQ(Pub("ecf", pub).records.size(), 600u);
    EXPECT_EQ(VerifyProblems(to), std::vector<std::string>{});
}

TEST_F(PubTest, CheckPartsIsTheServersRule)
{
    // verify reads the client pubs as the server's start-up check does (Versions.cpp CheckPubParts).
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    const fs::path pub = to / "pub";
    fs::remove(pub / "dat001.eif");
    fs::remove(pub / "dat002.eif");
    fx::WritePub(pub, "dat001.eif", "eif", std::vector<std::string>(1000, fx::Record("eif", "x"))); // one part of 1000
    // the server's pub problem first; the client overlay, which still holds the import's parts, no longer matches
    std::vector<std::string> problems;
    for (const std::string& problem : VerifyProblems(to)) {
        if (!problem.starts_with("client-overlay: ")) {
            problems.push_back(problem);
        }
    }
    ASSERT_EQ(problems.size(), 1u) << ::testing::PrintToString(problems);
    EXPECT_TRUE(Contains(problems[0], "1000 records, and the 0.0.28 client reads 900")) << problems[0];
    fx::WritePub(pub, "dat001.eif", "eif", std::vector<std::string>(800, fx::Record("eif", "x")), 400);
    EXPECT_TRUE(Contains(VerifyProblems(to).at(0), "400 records")); // a part before the last must be full
    std::string first = ReadBytes(pub / "dat001.eif");              // a count past what the parts hold
    first.replace(7, 2, fx::Encode(900, 2));
    fx::WriteBytes(pub / "dat001.eif", first);
    fs::remove(pub / "dat002.eif");
    EXPECT_TRUE(Contains(VerifyProblems(to).at(0), "the header counts 900 records, the parts hold 400"));
}

TEST_F(PubTest, UnreadableSourcePubs)
{
    Source();
    const fs::path path = src / "data" / "pub" / "dsl001.esf";
    const std::string data = ReadBytes(path);
    fx::WriteBytes(path, data.substr(0, data.size() - 20)); // the last record cut short
    const ImportRun run = RunImport();
    EXPECT_EQ(run.code, 1);
    EXPECT_EQ(Issues(run.Report(), "source_unreadable").at(0)["file"].Str(), "data/pub/dsl001.esf");
    EXPECT_FALSE(fs::exists(to));
}

TEST_F(PubTest, PartTooLargeToSend)
{
    Source();
    // 260 bytes a record: 78,000 in one part
    fx::WritePub(src / "data" / "pub", "dat001.eif", "eif",
                 std::vector<std::string>(300, fx::Record("eif", std::string(200, 'n'))));
    const ImportRun run = RunImport({"--accept-loss"});
    EXPECT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Issues(run.Report(), "part_too_large_to_send").at(0)["file"].Str(), "dat001.eif");
}

class ImportTest : public ProgramTest {};

TEST_F(ImportTest, ExitCodesAndModes)
{
    Source();
    ImportRun run = RunImport({"--check"});
    EXPECT_EQ(run.code, 3);
    EXPECT_EQ(run.Report()["exit_code"].Int(), 3);
    EXPECT_EQ(run.Report()["result"].Str(), "loss");
    EXPECT_EQ(run.Report()["mode"].Str(), "check");
    EXPECT_EQ(LastLine(run.err), "exit 3");
    EXPECT_FALSE(fs::exists(to));
    EXPECT_EQ(RunImport({"--dry-run"}).code, 3);
    EXPECT_FALSE(fs::exists(to));
    EXPECT_EQ(RunImport({"--dry-run", "--accept-loss"}).code, 0);
    EXPECT_FALSE(fs::exists(to));   // a dry run writes nothing
    EXPECT_EQ(RunImport().code, 3); // losses stop the run before anything is written
    EXPECT_FALSE(fs::exists(to));
    run = RunImport({"--accept-loss"});
    EXPECT_EQ(run.code, 0);
    EXPECT_EQ(run.Report()["result"].Str(), "accepted"); // every loss accepted
    std::size_t losses = 0;
    for (const Json& issue : run.Report()["issues"].Items()) {
        if (issue["severity"].Str() == "loss") {
            ++losses;
            EXPECT_TRUE(issue["accepted"].Bool());
            EXPECT_FALSE(issue.Has("accepted_entry"));
        } else {
            EXPECT_FALSE(issue.Has("accepted")) << issue["code"].Str();
        }
    }
    EXPECT_GT(losses, 0u);
    EXPECT_TRUE(fs::is_regular_file(to / "import" / "world-map.json"));
    run = RunImport({"--accept-loss"});
    EXPECT_EQ(run.code, 4); // never into a folder that is not empty
    EXPECT_TRUE(Contains(run.err, "not empty")) << run.err;
}

TEST_F(ImportTest, ADryRunWritesAndVerifiesWhateverItsLosses)
{
    Source();
    const fs::path work = tmp / "work";
    fs::create_directories(work);
    ImportRun run = RunImport({"--dry-run", "--work-dir", Text(work)});
    EXPECT_EQ(run.code, 3); // losses: a real run would need them accepted
    EXPECT_TRUE(Contains(run.err, "a real run needs --accept-loss")) << run.err;
    EXPECT_TRUE(
        Contains(run.err, "written to a scratch folder in " + Text(work) + " and checked: verify found 0 problems"))
        << run.err;
    EXPECT_TRUE(fs::is_empty(work)); // and removed
    EXPECT_FALSE(fs::exists(to));
    // A world that fails verify: the base's quests stay (--quests skip), and one of them, written as the import writes
    // its own, has LF line ends. Accepting the losses would not help.
    fx::WriteBytes(base / "quests" / "00009.txt",
                   "// Quest 9 from EOSERV, translated by verity-worldtool import\nMain\n{\n}\n");
    run = RunImport({"--dry-run", "--work-dir", Text(work), "--quests", "skip"});
    EXPECT_EQ(run.code, 1);
    EXPECT_TRUE(Contains(run.err, "quests/00009.txt: a line ends without a carriage return")) << run.err;
    EXPECT_TRUE(fs::is_empty(work));
    fs::remove(base / "quests" / "00009.txt");
    // Without --work-dir: beside --report-file, else beside --to; never the system's temporary folder.
    const fs::path reports = tmp / "reports";
    run = RunImport({"--dry-run", "--report-file", Text(reports / "dry.json")});
    EXPECT_TRUE(Contains(run.err, "written to a scratch folder in " + Text(reports) + " and checked")) << run.err;
    run = RunImport({"--dry-run"});
    EXPECT_TRUE(Contains(run.err, "written to a scratch folder in " + Text(tmp) + " and checked")) << run.err;
    EXPECT_EQ(Names(tmp), (std::vector<std::string>{"base", "eoserv", "reports", "work"}));
    EXPECT_EQ(RunImport({"--dry-run", "--work-dir", Text(tmp / "nowhere")}).code, 2);
    fs::create_directories(to);
    EXPECT_EQ(RunImport({"--dry-run", "--work-dir", Text(to)}).code, 2); // inside --to
}

TEST_F(ImportTest, AnAcceptLossFile)
{
    Source();
    ImportRun run = RunImport({"--check"});
    const verity::tools::JsonValue checked = run.report;
    std::vector<Json> losses;
    std::set<std::string> codes;
    for (const Json& issue : Json(&checked)["issues"].Items()) {
        if (issue["severity"].Str() == "loss") {
            losses.push_back(issue);
            codes.insert(issue["code"].Str());
        }
    }
    ASSERT_FALSE(losses.empty());
    const fs::path accept = tmp / "accept.json";
    const auto write = [&accept](const std::string& entries) {
        fx::WriteBytes(accept, R"({"format": 1, "accept": )" + entries + "}");
    };
    const auto entriesFor = [](const std::vector<std::string>& list, const std::string& more = "") {
        std::string out = "[";
        for (const std::string& code : list) {
            out += (out.size() > 1 ? ", " : "") + std::string(R"({"code": ")") + code + "\"}";
        }
        if (!more.empty()) {
            out += (out.size() > 1 ? ", " : "") + more;
        }
        return out + "]";
    };
    const std::vector<std::string> all(codes.begin(), codes.end());
    write(entriesFor(all));
    EXPECT_EQ(RunImport({"--check", "--accept-loss-file", Text(accept)}).code, 0);
    std::vector<Json> clamped;
    for (const Json& issue : losses) {
        if (issue["code"].Str() == "value_clamped") {
            clamped.push_back(issue);
        }
    }
    ASSERT_GT(clamped.size(), 1u);
    std::vector<std::string> others;
    for (const std::string& code : all) {
        if (code != "value_clamped") {
            others.push_back(code);
        }
    }
    const std::string key = clamped[0]["key"].Str();
    write(entriesFor(others, R"({"code": "value_clamped", "key": ")" + key + "\"}"));
    run = RunImport({"--accept-loss-file", Text(accept)});
    EXPECT_EQ(run.code, 3); // the other clamped values are not listed: nothing is written
    EXPECT_FALSE(fs::exists(to));
    EXPECT_TRUE(Contains(run.err, "not accepted: " + std::to_string(clamped.size() - 1) + " loss(es) " + Text(accept) +
                                      " does not list:"))
        << run.err;
    EXPECT_TRUE(Contains(run.err, "  value_clamped")) << run.err;
    const Json report = run.Report();
    EXPECT_EQ(report["accepted_by"].Str(), Text(accept));
    std::vector<std::string> uncovered;
    for (const Json& entry : report["uncovered"].Items()) {
        uncovered.push_back(entry["code"].Str());
        EXPECT_NE(entry["key"].Str(), key);
    }
    EXPECT_EQ(uncovered, std::vector<std::string>(clamped.size() - 1, "value_clamped"));
    EXPECT_EQ(report["result"].Str(), "loss");
    std::size_t named = 0;
    std::size_t unmarked = 0;
    std::size_t marked = 0;
    for (const Json& issue : Issues(report, "value_clamped")) {
        ++marked;
        if (issue["key"].Str() == key) {
            ++named; // the entry naming its key, by its index
            EXPECT_EQ(issue["accepted_entry"].Int(), static_cast<std::int64_t>(others.size()));
        } else {
            unmarked += issue["accepted_entry"].IsNull() ? 1U : 0U; // the rest are not marked
        }
    }
    EXPECT_GT(named, 0u);
    EXPECT_EQ(unmarked, marked - named);
    EXPECT_EQ(report["uncovered"].Size(), marked - named);
    write(entriesFor(all));
    run = RunImport({"--accept-loss-file", Text(accept)});
    EXPECT_EQ(run.code, 0);
    EXPECT_EQ(run.Report()["accepted_by"].Str(), Text(accept));
    EXPECT_EQ(run.Report()["result"].Str(), "accepted");
    std::size_t kept = 0; // all kept, each marked with its entry
    for (const Json& issue : run.Report()["issues"].Items()) {
        if (issue["severity"].Str() == "loss") {
            ++kept;
            EXPECT_TRUE(issue["accepted"].Bool());
            const std::int64_t entry = issue["accepted_entry"].Int();
            ASSERT_LT(static_cast<std::size_t>(entry), all.size());
            EXPECT_EQ(all[static_cast<std::size_t>(entry)], issue["code"].Str());
        }
    }
    EXPECT_EQ(kept, losses.size());
    fs::remove_all(to);
    for (const char* bad :
         {R"([{"code": "defaulted"}])", R"([{"code": "no_such_code"}])", R"([{"code": "value_clamped", "key": [1]}])",
          R"([{"code": "value_clamped", "detail": "x"}])"}) {
        write(bad);
        EXPECT_EQ(RunImport({"--check", "--accept-loss-file", Text(accept)}).code, 2) << bad;
    }
    for (const char* data :
         {R"({"accept": []})", R"({"format": 2, "accept": []})", R"({"format": 1, "accept": [], "note": "x"})",
          R"({"format": 1, "tool": "verity-dbtool import-eoserv", "accept": []})"}) {
        fx::WriteBytes(accept, data);
        EXPECT_EQ(RunImport({"--check", "--accept-loss-file", Text(accept)}).code, 2) << data;
    }
    fx::WriteBytes(accept, R"({"format": 1, "tool": "verity-worldtool import", "accept": []})");
    EXPECT_EQ(RunImport({"--check", "--accept-loss-file", Text(accept)}).code, 3); // its own tool: read
    fx::WriteBytes(accept, "not json");
    EXPECT_EQ(RunImport({"--check", "--accept-loss-file", Text(accept)}).code, 2);
    EXPECT_EQ(RunImport({"--check", "--accept-loss", "--accept-loss-file", Text(accept)}).code, 2);
}

TEST_F(ImportTest, WrongArgumentsAndSources)
{
    Source();
    const ToolRun usage = RunTool({"import", "--source", "eoserv"});
    EXPECT_EQ(usage.code, 2);
    EXPECT_EQ(LastLine(usage.err), "exit 2");
    EXPECT_EQ(
        RunTool({"import", "--source", "seose", "--from", Text(src), "--base", Text(base), "--to", Text(to)}).code, 2);
    EXPECT_EQ(RunImport({}, "reoserv").code, 5); // an EOSERV folder given as REOSERV: no Config.toml
    // --base is no GameServer folder
    EXPECT_EQ(
        RunTool({"import", "--source", "eoserv", "--from", Text(src), "--base", Text(tmp), "--to", Text(to)}).code, 2);
    const fs::path empty = tmp / "nothing";
    fs::create_directories(empty);
    EXPECT_EQ(
        RunTool({"import", "--source", "eoserv", "--from", Text(empty), "--base", Text(base), "--to", Text(to)}).code,
        5);
    const ImportRun run = RunImport({}, "etheos"); // an EOSERV folder given as etheos
    EXPECT_EQ(run.code, 5);
    EXPECT_EQ(run.Report()["issues"][0]["code"].Str(), "schema_unknown");
}

// A folder whose name the system's code page cannot spell (Cyrillic and CJK under Windows-1252): --to, --report-file
// and --dry-run each take it, and the world written there verifies.
TEST_F(ImportTest, AFolderOutsideTheCodePage)
{
    Source();
    const fs::path far = tmp / fs::path(u8"Сервер 中");
    to = far / "new";
    ImportRun run = RunImport({"--accept-loss", "--report-file", Text(far / "report.json")});
    EXPECT_EQ(run.code, 0) << run.err;
    EXPECT_TRUE(fs::is_regular_file(to / "import" / "server.ini.proposed"));
    EXPECT_TRUE(fs::is_regular_file(far / "report.json"));
    EXPECT_TRUE(VerifyProblems(to).empty());
    to = far / "dry";
    run = RunImport({"--accept-loss", "--dry-run", "--report-file", Text(far / "dry.json")});
    EXPECT_EQ(run.code, 0) << run.err;
    EXPECT_TRUE(Contains(run.err, "written to a scratch folder in " + Text(far) + " and checked")) << run.err;
    EXPECT_FALSE(fs::exists(to));
    // the scratch folder is checked against --to in any case of its letters, the Cyrillic ones too
    fs::create_directories(to);
#ifdef _WIN32
    const fs::path work = tmp / fs::path(u8"СЕРВЕР 中") / "DRY";
#else
    const fs::path work = to;
#endif
    EXPECT_EQ(RunImport({"--dry-run", "--work-dir", Text(work)}).code, 2);
}

// --to inside --base: the copy of the base would copy itself into itself. Refused before anything is written, as a
// dry run's scratch folder inside the base is.
TEST_F(ImportTest, ANewFolderInsideTheBaseIsRefused)
{
    Source();
    const std::vector<std::string> before = Names(base);
    to = base / "new";
    ImportRun run = RunImport({"--accept-loss"});
    EXPECT_EQ(run.code, 2) << run.err;
    EXPECT_TRUE(Contains(run.err, "inside --base")) << run.err;
    EXPECT_FALSE(fs::exists(to));
    to = tmp / "out";
    run = RunImport({"--accept-loss", "--dry-run", "--work-dir", Text(base / "pub")});
    EXPECT_EQ(run.code, 2) << run.err;
    EXPECT_TRUE(Contains(run.err, "inside --base")) << run.err;
    EXPECT_EQ(Names(base), before);
}

// Maps = past the original's map ids: EOSERV itself would make a Map for every id (world.cpp:424-430), billions for a
// typo. The import takes the REOSERV path's bound and says so.
TEST_F(ImportTest, MapsPastTheOriginalsIdsAreClamped)
{
    Source();
    Write("config.ini", ReadBytes(src / "config.ini") + "Maps = 2147483647\n");
    const ImportRun run = RunImport({"--accept-loss"});
    EXPECT_EQ(run.code, 0) << run.err;
    const std::vector<Json> clamped = Issues(run.Report(), "value_clamped");
    const auto maps =
        std::find_if(clamped.begin(), clamped.end(), [](const Json& issue) { return issue["key"].Str() == "Maps"; });
    ASSERT_NE(maps, clamped.end());
    EXPECT_EQ((*maps)["value"].Int(), 2147483647);
    EXPECT_EQ((*maps)["used"].Int(), 64008);
    EXPECT_EQ(Counts(run.Report(), "maps")[0], 64008);
}

TEST_F(ImportTest, TheNewFolder)
{
    Source();
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    const Json report = run.Report();
    EXPECT_EQ(Read("pub/dbb001.ebf"), fx::EmptyBoards()); // the base's own files stay
    EXPECT_EQ(Read("config/serial.ini"), "serial=base\r\n");
    EXPECT_TRUE(Read("quests/00001.txt").starts_with("// Quest 1 from EOSERV")); // the source's
    EXPECT_FALSE(fs::is_regular_file(to / "quests-source" / "00001.eqf"));       // exact: not copied
    EXPECT_TRUE(fs::is_regular_file(to / "quests-source" / "00003.eqf"));
    EXPECT_EQ(Names(to / "maps"), (std::vector<std::string>{"00001.emf", "00002.emf"}));
    EXPECT_EQ(Counts(report, "maps"), (std::array<std::int64_t, 3>{3, 2, 1}));
    // Maps = 3, but the source has no map 3: a loss that names it; the base's own map 3 does not stay.
    const std::vector<Json> missing = Issues(report, "source_missing");
    ASSERT_EQ(missing.size(), 1u);
    EXPECT_EQ(missing[0]["severity"].Str(), "loss");
    EXPECT_EQ(missing[0]["file"].Str(), "data/maps/00003.emf");
    EXPECT_EQ(missing[0]["key"].Str(), "3");
    std::vector<std::string> baseMaps;
    for (const Json& issue : Issues(report, "defaulted")) {
        if (Contains(issue["detail"].Str(), "base folder's maps")) {
            baseMaps.push_back(issue["detail"].Str());
        }
    }
    ASSERT_EQ(baseMaps.size(), 1u);
    EXPECT_TRUE(Contains(baseMaps[0], "00003.emf")) << baseMaps[0];
    // The world's own counts go into server.ini even without --write-config; the rest only with it.
    const std::string ini = Read("config/server.ini");
    EXPECT_TRUE(Contains(ini, "maxmaps=3\r\n")) << ini;
    EXPECT_TRUE(Contains(ini, "servername=Base Server")) << ini;
    EXPECT_FALSE(Exists("pub/dat003.eif"));
    EXPECT_EQ(Read("pub/ttd001.etf"), "ETF"); // EOSERV has no npc talk
    const Json quests = report["quests"];
    EXPECT_EQ(quests.Size(), 4u);
    EXPECT_EQ(quests["exact"].Int(), 2);
    EXPECT_EQ(quests["approximate"].Int(), 1);
    EXPECT_EQ(quests["untranslatable"].Int(), 5);
    EXPECT_EQ(quests["skipped"].Int(), 0);
    EXPECT_EQ(Issues(report, "quest_not_carried").at(0)["file"].Str(), "data/quests/00000.eqf");
    const ToolRun verify = RunTool({"verify", "--server", Text(to)});
    EXPECT_EQ(verify.code, 0) << verify.out;
    EXPECT_EQ(LastLine(verify.out), "exit 0");
}

TEST_F(ImportTest, WorldMapMatchesTheGoldenFile)
{
    // tests/fixtures/import/world/world-map.json is the database import's input for this world.
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    const verity::tools::JsonValue golden = ParseJson(ReadFixtureGolden("world-map.json"));
    EXPECT_TRUE(SameJson(ParseJson(Read("import/world-map.json")), golden)) << Read("import/world-map.json");
    EXPECT_EQ(Json(&golden)["format"].Int(), 1);
}

TEST_F(ImportTest, TheReportHoldsNoSecret)
{
    Source();
    const fs::path reportFile = tmp / "report.json";
    const ImportRun run = RunImport({"--accept-loss", "--report-file", Text(reportFile)});
    const std::string text = ReadBytes(reportFile);
    EXPECT_TRUE(SameJson(ParseJson(text), run.report));
    EXPECT_FALSE(Contains(text, "not-for-the-report"));
    EXPECT_FALSE(Contains(text, "PasswordSalt"));
    EXPECT_EQ(Issues(run.Report(), "config_not_carried").at(0)["lost"].Strings(),
              (std::vector<std::string>{"Host", "TimedSave"}));
#ifndef _WIN32
    EXPECT_EQ(fs::status(reportFile).permissions() & fs::perms::mask, fs::perms::owner_read | fs::perms::owner_write);
#endif
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(Text(reportFile))); // on Windows too: a protected DACL, the user alone
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(Text(to / "import" / "server.ini.proposed"))); // the settings
}

TEST_F(ImportTest, AReportThatCannotBeWrittenIsSaid)
{
    Source();
    const fs::path folder = tmp / "a-folder";
    fs::create_directories(folder);
    const ImportRun run = RunImport({"--check", "--accept-loss", "--report-file", Text(folder)});
    EXPECT_EQ(run.code, 1);
    EXPECT_TRUE(Contains(run.err, "the report could not be written to " + Text(folder))) << run.err;
}

// As verity-dbtool's OwnerOnlyFile.OnlyAFileItWroteIsOwnerOnly: the check is real (an ordinary file in the temporary
// folder is not owner-only), and the report the program writes over an ordinary file is made anew, so it is.
class OwnerOnlyTest : public ProgramTest {};

TEST_F(OwnerOnlyTest, OnlyAFileItWroteIsOwnerOnly)
{
    const fs::path ordinary = tmp / "ordinary.json";
    fx::WriteBytes(ordinary, "{}");
    EXPECT_FALSE(verity::tools::IsOwnerOnlyFile(Text(ordinary)));
    Source();
    const ImportRun run = RunImport({"--check", "--accept-loss", "--report-file", Text(ordinary)});
    EXPECT_EQ(run.code, 0) << run.err;
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(Text(ordinary)));
    EXPECT_TRUE(SameJson(ParseJson(ReadBytes(ordinary)), run.report));
}

class NewsAndConfigTest : public ProgramTest {};

TEST_F(NewsAndConfigTest, NewsAndTheWelcomeMessage)
{
    Source();
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Read("config/news.ini"), "First news\r\n  \r\n # not a comment\r\nSecond news\r\n");
    EXPECT_EQ(Counts(run.Report(), "welcome"), (std::array<std::int64_t, 3>{1, 1, 0})); // joinmessage
    EXPECT_EQ(Counts(run.Report(), "news"), (std::array<std::int64_t, 3>{4, 4, 0}));    // news.ini's lines
    const std::string proposed = Read("import/server.ini.proposed");
    EXPECT_TRUE(Contains(proposed, "joinmessage=Welcome to the source server!\r\n")) << proposed;
    EXPECT_TRUE(Contains(proposed, "maxplayers=175\r\n")) << proposed; // config_local overrides config
    EXPECT_TRUE(Contains(proposed, "startmap=2\r\n")) << proposed;
    EXPECT_TRUE(Contains(Read("config/server.ini"), "servername=Base Server")); // not written without the flag
}

std::vector<std::string> CrLfLines(const std::string& text)
{
    std::vector<std::string> lines;
    for (std::size_t start = 0;;) {
        const std::size_t end = text.find("\r\n", start);
        lines.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) {
            return lines;
        }
        start = end + 2;
    }
}

TEST_F(NewsAndConfigTest, WriteConfig)
{
    Source();
    fx::WriteBytes(base / "config" / "server.ini", "ServerName=Base\r\nPORT = 8090\r\nport=1\r\nother=keep\r\n");
    ASSERT_EQ(RunImport({"--accept-loss", "--write-config"}).code, 0);
    std::vector<std::string> lines = CrLfLines(Read("config/server.ini"));
    // Not port: it would become the TCP port, should TCP be turned on.
    ASSERT_GE(lines.size(), 4u);
    EXPECT_EQ(std::vector<std::string>(lines.begin(), lines.begin() + 4),
              (std::vector<std::string>{"ServerName=Base", "PORT = 8090", "port=1", "other=keep"}));
    EXPECT_NE(std::find(lines.begin(), lines.end(), "maxplayers=175"), lines.end());
    EXPECT_NE(std::find(lines.begin(), lines.end(), "joinmessage=Welcome to the source server!"), lines.end());
    EXPECT_TRUE(Contains(Read("import/server.ini.proposed"), "port=8079\r\n")); // still proposed
    fs::remove_all(to);
    ASSERT_EQ(RunImport({"--accept-loss", "--write-config", "--write-port"}).code, 0);
    lines = CrLfLines(Read("config/server.ini"));
    ASSERT_GE(lines.size(), 4u);
    EXPECT_EQ(std::vector<std::string>(lines.begin(), lines.begin() + 4),
              (std::vector<std::string>{"ServerName=Base", "port=8079", "port=1", "other=keep"}));
    fs::remove_all(to);
    const ImportRun run = RunImport({"--accept-loss", "--write-port"});
    EXPECT_EQ(run.code, 2); // --write-port goes with --write-config
    EXPECT_EQ(LastLine(run.err), "exit 2");
}

std::vector<std::string> OutputLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
    }
    return lines;
}

// "<file>: record N runs past the end of the file" on a line of `out`.
bool RecordRunsPast(const std::string& out, const std::string& file)
{
    for (const std::string& line : OutputLines(out)) {
        const std::size_t at = line.find(file + ": record ");
        if (at == std::string::npos) {
            continue;
        }
        std::size_t digits = at + file.size() + 9;
        const std::size_t start = digits;
        while (digits < line.size() && line[digits] >= '0' && line[digits] <= '9') {
            ++digits;
        }
        if (digits > start && line.compare(digits, std::string::npos, " runs past the end of the file") == 0) {
            return true;
        }
    }
    return false;
}

class VerifyTest : public ProgramTest {};

TEST_F(VerifyTest, VerifyFindsAChangedByte)
{
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    EXPECT_EQ(RunTool({"verify", "--server", Text(to)}).code, 0);
    const fs::path path = to / "pub" / "dat002.eif";
    std::string data = ReadBytes(path); // the first record's name length: 200 more bytes than there are
    data[10] = static_cast<char>(201);
    fx::WriteBytes(path, data);
    ToolRun run = RunTool({"verify", "--server", Text(to)});
    EXPECT_EQ(run.code, 1);
    EXPECT_TRUE(RecordRunsPast(run.out, "dat002.eif")) << run.out;
    const std::vector<std::string> lines = OutputLines(run.out);
    ASSERT_GE(lines.size(), 2u);
    const std::string& summary = lines[lines.size() - 2];
    EXPECT_TRUE(summary.starts_with("verify: ") && summary.size() > 8 && summary[8] >= '1' && summary[8] <= '9' &&
                Contains(summary, " problem(s) in "))
        << summary;
    EXPECT_EQ(lines.back(), "exit 1");
    run = RunTool({"verify", "--server", Text(tmp / "nowhere")});
    EXPECT_EQ(run.code, 2);
    EXPECT_EQ(LastLine(run.out), "exit 2");
}

TEST_F(VerifyTest, VerifyFindsAServerPubTheLoaderReadsDifferently)
{
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    const fs::path path = to / "pub" / "din001.eid";
    fx::WriteBytes(path, ReadBytes(path) + "trailing bytes beyond the last inn");
    const ToolRun run = RunTool({"verify", "--server", Text(to)});
    EXPECT_EQ(run.code, 1);
    EXPECT_TRUE(Contains(run.out, "din001.eid")) << run.out;
}

// client-overlay/ (EOSERV_IMPORT.md 4.3), the server's client pubs and maps for the site (verity-assets --overlay),
// and verify --site, which compares a site's assets folder with the server's byte for byte.
class OverlayTest : public ProgramTest {};

TEST_F(OverlayTest, TheOverlayIsTheServersFiles)
{
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    const fs::path overlay = to / "client-overlay";
    EXPECT_EQ(Names(overlay / "pub"),
              (std::vector<std::string>{"dat001.ecf", "dat001.eif", "dat002.eif", "dsl001.esf", "dtn001.enf"}));
    EXPECT_EQ(Names(overlay / "maps"), (std::vector<std::string>{"00001.emf", "00002.emf"}));
    EXPECT_EQ(Read("client-overlay/pub/dat002.eif"), Read("pub/dat002.eif"));
    ToolRun run = RunTool({"verify", "--server", Text(to), "--site", Text(overlay)});
    EXPECT_EQ(run.code, 0) << run.out; // the overlay itself is a site with exactly the server's files
    EXPECT_TRUE(Contains(run.out, "verify: 0 problem(s)")) << run.out;
    fx::WriteBytes(overlay / "maps" / "00002.emf", ReadBytes(overlay / "maps" / "00002.emf") + "x");
    run = RunTool({"verify", "--server", Text(to)});
    EXPECT_EQ(run.code, 1);
    EXPECT_TRUE(Contains(run.out, "client-overlay: maps/00002.emf: the site's copy differs")) << run.out;
}

TEST_F(OverlayTest, VerifySiteNamesEachDifference)
{
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    const fs::path site = tmp / "site";
    CopyTree(to / "client-overlay", site);
    fs::remove(site / "maps" / "00001.emf");
    std::string eif = ReadBytes(site / "pub" / "dat001.eif");
    eif[12] = 'Z';
    fx::WriteBytes(site / "pub" / "dat001.eif", eif);
    fx::WriteBytes(site / "pub" / "dat003.eif", "EIF");
    const ToolRun run = RunTool({"verify", "--server", Text(to), "--site", Text(site)});
    EXPECT_EQ(run.code, 1);
    EXPECT_TRUE(Contains(run.out, "site: maps/00001.emf: the site does not have it")) << run.out;
    EXPECT_TRUE(Contains(run.out, "site: pub/dat001.eif: the site's copy differs")) << run.out;
    EXPECT_TRUE(Contains(run.out, "site: pub/dat003.eif: on the site but not on the server")) << run.out;
    EXPECT_EQ(RunTool({"verify", "--server", Text(to), "--site", Text(tmp / "nowhere")}).code, 2);
    EXPECT_EQ(RunTool({"verify", "--server", Text(to), "--site", ""}).code, 0); // empty: not given
}

} // namespace
