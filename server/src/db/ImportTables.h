// The two tables of verity-dbtool import-eoserv (docs/server/EOSERV_IMPORT.md 2.3, 8.4; SCHEMA.md): neither is the
// original's, and the original's units never read them.
//   endl_import_passwords  the carried passwords of imported accounts, until each account's first login
//                          (ADAPTATIONS.md A-IMPORTPW): verity-server reads it once at start-up, never again
//   endl_import_runs       which import filled the database (idempotency); only the import reads it
#pragma once

#include "db/Database.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace verity::db {

// endl_import_passwords' salt and stored columns: VARCHAR(255). The import never gives them a longer value, which a
// MariaDB without strict mode would cut without a word.
inline constexpr std::size_t kImportPasswordColumnBytes = 255;

inline constexpr const char* kImportPasswordsTable = "endl_import_passwords";
inline constexpr const char* kImportRunsTable = "endl_import_runs";

// Creates both tables when they are missing (the same DDL on SQLite and MySQL).
void CreateImportTables(Connection& c);
bool HasImportPasswordsTable(Connection& c);
bool HasImportRunsTable(Connection& c);

// Deletes the resume tokens (endl_resume_tokens, A-RESUME) of every account, or of the account `ident`: a token is
// keyed by ident_account, so one left behind would log in to whatever account has that ident next. Nothing when the
// table is not there (the server makes it at start-up).
void ClearResumeTokens(Connection& c, std::optional<long long> ident = std::nullopt);

struct ImportedPasswordRow {
    long long ident = 0;
    std::string account;
    std::string scheme;
    std::string salt;
    std::string stored;
};

// What verity-server does at start-up under argon2id: deletes the rows of accounts that already have a
// password_hash (their first login is done), then returns the rest. Empty when the table is not there.
std::vector<ImportedPasswordRow> TakeImportedPasswords(Connection& c);

// What a --merge run moved its rows past: the target's highest ident of each table before it. The source's row of
// ident n went in as n + that table's value (a carried password with its account).
struct MergeBase {
    long long accounts = 0;
    long long characters = 0;
    long long guilds = 0;
    long long banlist = 0;
};

struct ImportRun {
    long long runId = 0;
    std::string source;
    std::string fingerprint;        // hex, without "sha256:"
    std::string phase;              // "done", or the table a MariaDB load is filling ("guilds" ... "passwords")
    long long lastIdent = 0;        // a load: the last key of `phase`'s table whose batch is finished
    std::optional<MergeBase> merge; // a --merge run's; none for an import into an empty target
};

// The runs recorded in endl_import_runs, oldest first (none when the table is not there).
std::vector<ImportRun> ImportRuns(Connection& c);
// A finished run (an import in one transaction): its row, phase "done". Returns its run_id.
long long RecordImportRun(Connection& c, const std::string& source, const std::string& fingerprintHex,
                          long long started, long long finished);
// A MariaDB load (EOSERV_IMPORT.md 8.4): its row at the start, in `phase` with nothing finished; then each finished
// batch; then "done". run_id is given, not left to the database, so the same DDL serves SQLite and MySQL.
long long BeginImportRun(Connection& c, const std::string& source, const std::string& fingerprintHex,
                         const std::string& phase, long long started);
void AdvanceImportRun(Connection& c, long long runId, const std::string& phase, long long lastIdent);
void FinishImportRun(Connection& c, long long runId, long long finished);
// The idents run `runId` (a --merge) moved its rows past, for verify-import --merge.
void RecordMergeBase(Connection& c, long long runId, const MergeBase& base);

} // namespace verity::db
