// What the program tests (world_program_*_test.cpp) share: verity-worldtool run as an operator runs it, on the fixture
// worlds (world_fixture.h), and the original's files read back as the original reads them, by the test's own readers
// (none of them is the tool's code).
//
// The program is VERITY_WORLDTOOL (a path, from the repository when relative) when it is set, else this build's.
#pragma once

#include "world_fixture.h"

#include "SeededRandom.h"
#include "verity/tools/Json.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::worldprogram {

namespace fs = std::filesystem;
namespace fx = verity::worldfixture;

// -- the program ---------------------------------------------------------------------------------------------------

struct ToolRun {
    int code = 0;
    std::string out;
    std::string err;
};

// One run of the program, at the lowest priority, with no console window and no input: its exit code and output.
// A run past 300 seconds is killed and fails the test.
ToolRun RunTool(const std::vector<std::string>& args);

// verify's problems for a server folder (none when it finds none), from its output.
std::vector<std::string> VerifyProblems(const fs::path& folder);

// The last line of `text` once its outer blanks are trimmed ("" for none).
std::string LastLine(const std::string& text);

// A path as the program takes it: UTF-8.
std::string Text(const fs::path& path);

std::string ReadBytes(const fs::path& path);
// The names in `folder`, sorted.
std::vector<std::string> Names(const fs::path& folder);

// -- JSON ----------------------------------------------------------------------------------------------------------

// A read-only view of a JSON value: a member or an item that is not there is an empty view.
class Json {
public:
    Json() = default;
    explicit Json(const tools::JsonValue* value) : value_(value) {}

    Json operator[](std::string_view key) const;
    Json operator[](std::size_t index) const;
    bool Has(std::string_view key) const;
    bool IsNull() const { return value_ == nullptr || value_->kind == tools::JsonValue::Kind::Null; }
    std::string Str() const;
    std::int64_t Int() const;
    bool Bool() const;
    std::size_t Size() const;
    std::vector<Json> Items() const;
    std::vector<std::string> Strings() const;
    std::vector<std::string> Keys() const;
    const tools::JsonValue* get() const { return value_; }

private:
    const tools::JsonValue* value_ = nullptr;
};

tools::JsonValue ParseJson(const std::string& text);
// Two documents equal as values: members in any order.
bool SameJson(const tools::JsonValue& a, const tools::JsonValue& b);
// An object's member, added when it is not there; RemoveMember drops it.
tools::JsonValue& Member(tools::JsonValue& object, const std::string& key);
void RemoveMember(tools::JsonValue& object, const std::string& key);

// The report's issues with `code`.
std::vector<Json> Issues(const Json& report, std::string_view code);
// A report's counts for `what`: read, written, skipped.
std::array<std::int64_t, 3> Counts(const Json& report, std::string_view what);

// -- the original's files, read as the original reads them -----------------------------------------------------------

// DecodeNumber: base 253, each digit + 1, in order; a 254 (or a 0) ends the number.
std::int64_t Decode(std::string_view data);

std::string PartName(std::string_view kind, int part);
// The size of the record at `at`, or 0 when it runs past the end (the server's Versions.cpp recordSize).
std::size_t RecordSize(std::string_view kind, std::string_view data, std::size_t at);
// The number of whole records in one part file, after its 10-byte header.
std::size_t RecordsIn(std::string_view kind, const fs::path& path);

// A client pub read from its first part and the parts after it until its header's count, as EOSERV reads one.
struct Pub {
    Pub(std::string_view kind, const fs::path& folder);
    std::string NameOf(std::size_t index) const;
    std::int64_t Field(std::size_t index, std::pair<std::size_t, int> at) const;

    std::string kind;
    std::string header;
    std::vector<std::string> records;
    std::vector<fs::path> partsRead;
};

// The server pubs as the original's loaders read them, step for step: Shopvalues.cpp LoadShops (its loop ends when 9
// bytes or fewer are left), Learnvalues.cpp LoadSkillMasters, Innvalues.cpp LoadInns (15 bytes or fewer),
// Npcvalues.cpp LoadDrops (an npc's later records add to its list) and LoadTalk. Each fails the test on a wrong magic.
std::vector<fx::Shop> ReadShops(const std::string& data);
std::vector<fx::Master> ReadMasters(const std::string& data);
std::vector<fx::Inn> ReadInns(const std::string& data);
std::map<std::int64_t, std::vector<fx::Drop>> ReadDrops(const std::string& data);
std::vector<fx::Talk> ReadTalk(const std::string& data);

// The original's quest reader (Questengine.cpp LoadQuest's tokenizer and ParseToken, :270-460), for reading back what
// the import writes: the words it registers, and its 4 arguments to an action or rule.
constexpr std::size_t kArgSlots = 4;
constexpr std::int64_t kCounterSlots = 5; // Playerquest.h QUEST_COUNTER_SLOTS
using Arguments = std::array<std::string, kArgSlots>;

struct OriginalAction {
    std::string name;
    Arguments args;
    bool operator==(const OriginalAction&) const = default;
};

struct OriginalRule {
    std::string name;
    Arguments args;
    std::string next; // its goto
    bool operator==(const OriginalRule&) const = default;
};

struct OriginalState {
    std::string name;
    std::string desc;
    std::vector<OriginalAction> actions;
    std::vector<OriginalRule> rules;
};

struct OriginalQuest {
    std::optional<std::string> name;
    std::optional<std::int64_t> version;
    std::vector<OriginalState> states;
};

// The tokens as LoadQuest cuts them: at a space, tab, comma, ; or line end (which also drops the character before the
// \n), with ( ) { } on their own, "a text" as one token (none when empty), // to the line end skipped.
std::vector<std::string> OriginalTokens(std::string_view text);
OriginalQuest ReadOriginal(std::string_view text);

// The golden translations (QuestFixtures()/translated) and expected.json's "quests".
std::string GoldenQuest(const std::string& name);
const tools::JsonValue& ExpectedQuests();

// -- the seeded corruption -------------------------------------------------------------------------------------------

// The mutation runs' numbers: the test fixtures' generator (tools/flows/SeededRandom.h), the same on every platform.
// From the same seed it draws the same numbers, so each run corrupts the same file in the same way
// as the runs first recorded with these seeds.
class Seeded {
public:
    explicit Seeded(std::uint32_t seed) : random_(seed) {}
    // 0 to n - 1, for n > 0.
    std::size_t Below(std::size_t n) { return static_cast<std::size_t>(random_.Below(static_cast<std::int64_t>(n))); }
    // lo to hi, both included.
    int Between(int lo, int hi) { return static_cast<int>(random_.Between(lo, std::int64_t{hi} + 1)); }
    template <typename T> const T& Choice(const std::vector<T>& from) { return from[Below(from.size())]; }

private:
    flows::SeededRandom random_;
};

// One seeded corruption of a file: cut short, bytes changed, or garbage added. Returns how.
std::string Corrupt(Seeded& rng, const fs::path& path);

// A copy of the folder `from` at `to`, which must not be there.
void CopyTree(const fs::path& from, const fs::path& to);

// -- the tests' folder
// -------------------------------------------------------------------------------------------------

struct ImportRun {
    int code = 0;
    tools::JsonValue report; // null when the program wrote none
    std::string err;
    Json Report() const { return Json(&report); }
};

// A fresh temporary folder a test, with the stand-in GameServer folder in base/; the source goes to eoserv/ (or where
// a test points src), the import to out/.
class ProgramTest : public ::testing::Test {
protected:
    void SetUp() override;
    void TearDown() override;

    // The EOSERV (or etheos) world at src.
    void Source(std::string_view kind = "eoserv");
    // A file of the source, as it is.
    void Write(const std::string& rel, std::string_view text);
    ImportRun RunImport(const std::vector<std::string>& extra = {}, const std::string& kind = "eoserv");
    // A file the import wrote.
    std::string Read(const std::string& rel) const;
    bool Exists(const std::string& rel) const;
    // import/server.ini.proposed's keys and values.
    std::map<std::string, std::string> Proposed() const;

    fs::path tmp;
    fs::path base;
    fs::path src;
    fs::path to;
};

} // namespace verity::worldprogram
