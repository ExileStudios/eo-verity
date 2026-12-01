// What the EOSERV/etheos and REOSERV conversions share (docs/server/EOSERV_IMPORT.md, sections 1 and 3): the value
// helpers, Windows-1252 text, and a base class that holds the run's source, options, report and rows and puts each
// issue into the report. Internal to verity-dbtool import-eoserv.
#pragma once

#include "tools/import/Eoserv.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace verity::import::detail {

// The original's width of an account's and a character's name (endl_accounts.account, endl_characters.name).
inline constexpr std::size_t kNameWidth = 16;

// The original's _ci comparison key (SCHEMA.md): case and trailing spaces ignored.
std::string nameKey(const std::string& s);
long long toInt(const Value& v, long long otherwise = 0);
std::string toText(const Value& v);
Value text(const std::string& s);
Value number(long long n);
// A Unix time as the DATE the original writes ("YYYY-MM-DD", UTC); NULL for 0 or less.
Value date(long long unixTime);
// "YYYY-MM-DD[ HH:MM:SS]" (a SQL DATETIME, UTC) as Unix time; 0 when it is none.
long long unixTimeOf(const std::string& datetime);

using Entries = std::vector<std::pair<long long, long long>>;

// One quest of a character's progress as its source keeps it (EOSERV_IMPORT.md 6.3), for ConverterBase::quests.
struct QuestProgress {
    enum class Kind {
        Active,   // being done, at stateName
        Ended,    // ended (End): the original's history, where a quest never starts again
        Restarts, // done for now but not ended (a daily reset): the original starts it again
    };
    long long questId = 0;
    Kind kind = Kind::Active;
    std::string stateName;                  // an active quest's source state, lower case; "" when it has none
    std::string unnamed;                    // why an active quest has no state name (the issue's detail)
    long long npcKills = 0;                 // the one NPC's kill count; -1 when it counts more than one NPC
    long long playerKills = 0;              // its player kill count
    std::vector<std::string> otherProgress; // progress the original has no counter for ("useditem/5=2", ...)
};

// DetectSchema for a database with REOSERV's tables (Reoserv.cpp): fills report.sourceKind and sourceSchema; false for
// a legacy REOSERV database, one missing a table or column the import reads, or another --source than reoserv.
bool DetectReoserv(const Source& source, const std::string& requestedKind, Report& report);

class ConverterBase {
protected:
    ConverterBase(const Source& source, const Options& options, Report& report, bool utf8)
        : source_(source), options_(options), report_(report), utf8_(utf8)
    {
    }

    // A source text in the client's code page; `table`/`key`/`field` name it in an issue.
    std::string clientText(const Value& v, const std::string& table, const std::string& key, const std::string& field);
    // `s` held to the original's column width; a longer value is cut and reported.
    std::string fit(const std::string& s, std::size_t width, const std::string& table, const std::string& key,
                    const std::string& field);
    long long clamp(long long v, long long low, long long high, const std::string& table, const std::string& key,
                    const std::string& field, const char* code = "value_clamped");
    // An issue whose key and detail are in the source's text encoding (its names as it has them): the report holds
    // them as UTF-8 (EOSERV_IMPORT.md 8.5), the form an --accept-loss-file names them in too.
    void issue(const std::string& code, const std::string& table, const std::string& key, const std::string& field,
               const std::string& detail, Entries lost = {});
    // Source text (UTF-8, or Windows-1252) as UTF-8.
    std::string reportText(const std::string& sourceText) const;

    // The names a table has taken, as the original stores them: the first `width` bytes (its column), case and trailing
    // spaces ignored (nameKey). Each maps to the first row's name as the source has it, and to its whole key.
    struct TakenName {
        std::string sourceName;
        std::string whole;
    };
    using TakenNames = std::map<std::string, TakenName>;
    // Why one more row of the table cannot be stored under `name` (it is empty, or an earlier row is stored under the
    // same name, so the original would keep one of them); nullopt when it can. The detail of its duplicate_name.
    static std::optional<std::string> nameTaken(const TakenNames& taken, const std::string& name, std::size_t width);
    static void takeName(TakenNames& taken, const std::string& name, std::size_t width, const std::string& sourceName);
    static Value get(const Table& t, const Row& r, const char* column)
    {
        return t.has(column) ? r[t.index(column)] : std::nullopt;
    }
    // A number column of `t`'s row `r` (one of t.rows): `otherwise` when it is NULL, empty or not there. A value that
    // is not a whole number ("12abc", or past 64 bits) is read as its leading number (`otherwise` when it has none,
    // the 64-bit limit past it) and reported as value_clamped, keyed by its row.
    long long intOf(const Table& t, const Row& r, const char* column, long long otherwise = 0);
    // The rows of `t` in the order of the columns `by` (numbers as numbers, text by its client-text name key), ties in
    // source order. EOSERV's tables have no row id: SQLite gives its rows in creation order but a mysqldump in
    // primary-key order, so reading both in this order makes the same rows import the same (EOSERV_IMPORT.md 1.1).
    std::vector<const Row*> ordered(const Table& t, std::initializer_list<const char*> by) const;
    // An id past the imported pub's records (world-map.json pub_counts): a warning, kept.
    void checkId(long long id, const char* pub, const std::string& key, const std::string& field);
    // The two 255-byte columns of a list; what does not fit is reported as blob_overflow.
    std::pair<std::string, std::string> blob(const Entries& entries, const std::string& key, const char* field);
    // A character's quests into the original's questcache (active quests, "id:state:version:c1:...:c5:", then "EOF",
    // one column) and questblob/questblob2 (ended quests, "id:", then "EOF", two columns), through world-map.json's
    // translated quests: a state by its name in `states`, the KilledNpcs count in its `counters` slot.
    struct QuestColumns {
        std::string cache;
        std::string history1;
        std::string history2;
    };
    QuestColumns quests(const std::vector<QuestProgress>& progress, const std::string& key, const char* field);
    // hp_max, mp_max and sp_max replayed from the level (LevelBase), reported once for `written` characters.
    void reportBaseStats(std::size_t written);

    // A character's name, checked as the original stores it (1.3): false, and the row skipped, when another has it;
    // otherwise taken, with a name a 0.0.28 player cannot type and an account's fourth character reported.
    // `accountField` is the source column that names the account.
    bool takeCharacterName(TakenNames& taken, std::map<long long, int>& perAccount, long long account,
                           const std::string& name, const std::string& sourceName, const std::string& key,
                           const char* accountField, Count& count);

    // The source's names of the character columns EOSERV and REOSERV keep alike (1.3), mapped the same way.
    struct CharacterColumns {
        const char* admin;
        const char* experience;
        const char* hairStyle;
        const char* hairColor;
        const char* goldBank;
        const char* bankLevel;
        const char* statPoints;
        const char* skillPoints;
        // strength, wisdom, intelligence, agility, constitution, charisma
        std::array<const char*, 6> stats;
    };
    // ident_class and privilege: class 0 (none) becomes 1, as the original creates with
    void putClassAndPrivilege(const Table& t, const Row& r, const std::string& key, const CharacterColumns& columns,
                              TargetRow& row);
    // experience to stat_charisma: the level, the look, the place, hp_max/mp_max/sp_max from the level, the bank and
    // the stats; karma (0 to 2000 in both, 1000 neutral) as the original's alignment (-1000 to 1000)
    void putLevelAndStats(const Table& t, const Row& r, const std::string& key, const CharacterColumns& columns,
                          TargetRow& row);
    // what the original has no place for: a fiance, a hidden flag (13)
    void reportFianceAndHidden(const Table& t, const Row& r, const std::string& key);
    // The source's tables with rows that the conversion did not read.
    void notCarriedTables(const std::set<std::string>& read);

    const Source& source_;
    const Options& options_;
    Report& report_;
    Converted out_;

private:
    bool utf8_;
    std::set<std::tuple<const Table*, const Row*, std::string>> notWhole_; // intOf's values reported already
};

} // namespace verity::import::detail
