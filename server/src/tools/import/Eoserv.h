// verity-dbtool import-eoserv's conversion (docs/server/EOSERV_IMPORT.md, sections 1 to 3 and 6.3): an EOSERV, etheos
// or REOSERV database, as Source read it, into the rows of the original's endl_accounts, endl_characters, endl_guilds
// and endl_banlist, and the carried passwords of endl_import_passwords, with every issue in the report.
#pragma once

#include "db/Database.h"
#include "security/Password.h"
#include "tools/import/Boards.h"
#include "tools/import/Report.h"
#include "tools/import/Source.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace verity::import {

// A translated quest in world-map.json: its id in the original (its NPC's vendor id) and version, each state's index
// in the translated quest, each counting state's counter slot, and (when given) the source quest's state names in
// file order, which REOSERV's progress counts in.
struct WorldQuest {
    long long id = 0;
    long long version = 0;
    std::map<std::string, int> states;   // state name (lower case) -> index in the translated quest
    std::map<std::string, int> counters; // state name -> its one KilledNpcs rule's counter slot, 0 to 4
    bool hasSourceStates = false;
    std::vector<std::string> sourceStates; // source_states: the source's state names (lower case), in file order
};

// import/world-map.json (14.1), format 1.
struct WorldMap {
    bool given = false;
    int defaultHome = 0;
    std::map<std::string, int> homes;           // a home.ini name, or a REOSERV inn's name (lower case) -> its index
    std::size_t quests = 0;                     // translated quests
    std::map<long long, WorldQuest> questMap;   // by source quest id
    std::map<std::string, long long> pubCounts; // "eif", "enf", "esf", "ecf" -> records
};

// Reads a world-map.json; throws SourceError for a file that is not one, or of a format other than 1.
WorldMap ReadWorldMap(const std::string& path);

// What an EOSERV SHA-256 value becomes. Argon2id is slow on purpose, so only rows that are loaded pay for it.
enum class PasswordValues {
    Wrapped,     // Argon2id over the value (security/ImportedPassword.h)
    Placeholder, // a value of the same form and length (--dry-run, or a --resume whose staging file holds the rows)
    Counted,     // nothing: --check counts them
};

struct Options {
    std::string requestedKind;     // "eoserv", "etheos", or "" to take what the schema says
    std::string salt = "ChangeMe"; // EOSERV's PasswordSalt; its default when the config has none
    bool seoseCompat = false;
    WorldMap world;
    security::PasswordPolicy policy; // the Argon2id parameters the SHA-256 values are wrapped with
    PasswordValues passwordValues = PasswordValues::Wrapped;
    std::int64_t now = 0; // Unix time: which bans have run out
    // REOSERV's board_posts into Converted::boards (--boards-to); its admin board, staff-only there, is not carried
    bool boards = false;
    long long adminBoard = 5;
    std::string adminBoardFrom; // the setting it was read from, or "" for REOSERV's default
};

// A row for one target table: (column, value), in the table's column order.
using TargetRow = std::vector<std::pair<std::string, Value>>;

struct ImportedPassword {
    long long ident = 0;
    std::string scheme; // security/ImportedPassword.h: eoserv-sha256, etheos-bcrypt or reoserv-argon2id
    std::string salt;   // PasswordSalt; REOSERV: the account name as REOSERV stored it
    std::string stored; // the scheme's value (eoserv-sha256: Argon2id PHC string over the SHA-256 hex)
    std::string source; // the source's own value (eoserv-sha256: the SHA-256 hex), which verify-import checks
};

struct Converted {
    std::vector<TargetRow> accounts;
    std::vector<TargetRow> characters;
    std::vector<TargetRow> guilds;
    std::vector<TargetRow> banlist;
    std::vector<ImportedPassword> passwords;
    Boards boards; // REOSERV's posts, when Options::boards
};

// The source's kind and schema version (1.1): fills report.sourceKind and sourceSchema. False (with a
// schema_unknown issue, or a note) when the source is none the importer takes; the run then stops with exit 5.
bool DetectSchema(const Source& source, const std::string& requestedKind, Report& report);

// Every mapping of 1.2 to 1.6, for the kind DetectSchema put in report.sourceKind. Issues go into the report; an
// error issue (duplicate_name) means nothing may be written. report.counts gets read/written/skipped per table.
Converted Convert(const Source& source, const Options& options, Report& report);

// The REOSERV half of Convert (Reoserv.cpp), with its quest progress (6.3).
Converted ConvertReoserv(const Source& source, const Options& options, Report& report);

// SHA-256 over the source's rows in key order and `options`: the same source and options give the same value.
std::string Fingerprint(const Source& source, const std::string& options);

// The original's Db_SanitizeString (Mysqlcontrols.cpp): the 21 characters removed, the rest lower case.
std::string OriginalSanitize(const std::string& text);

// The base hp, tp and sp the original's level-ups give a character created at level 0 that reached `level`
// (Packets.cpp character create: 10, 10, 20; Players::Player_LevelUp per level), with random(2) taken as 1 on every
// second level (floor(level / 2) in all), so the result is deterministic. Each is held to 64000.
struct BaseStats {
    int hp = 0;
    int tp = 0;
    int sp = 0;
};
BaseStats LevelBase(int level);

// A list as the original saves it (Players.cpp): "id:n:" per entry, then "EOF", cut into two 255-byte columns.
// Entries that do not fit in 510 bytes are left out and returned in `lost`.
std::pair<std::string, std::string> OriginalBlob(const std::vector<std::pair<long long, long long>>& entries,
                                                 std::vector<std::pair<long long, long long>>& lost);

// Writes the converted rows into `target` (inside the caller's transaction), with MySQL literals.
void WriteConverted(db::Connection& target, const Converted& rows);

} // namespace verity::import
