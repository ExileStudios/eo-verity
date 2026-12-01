// import-eoserv into MariaDB (docs/server/EOSERV_IMPORT.md 8.4). The original's tables are MyISAM, without
// transactions, so the converted rows go first into a complete SQLite staging file, then into the target in batches by
// key range. Each finished batch is recorded in endl_import_runs, and a batch is deleted and inserted again by its
// range, so loading it twice gives the same rows: after a crash, --resume continues from the last finished batch.
#pragma once

#include "db/Database.h"
#include "db/ImportTables.h"
#include "tools/import/Eoserv.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace verity::import {

// The tables a load fills, in order: the phase name endl_import_runs records, the table, and its key column.
struct LoadTable {
    const char* phase;
    const char* table;
    const char* key;
};
const std::vector<LoadTable>& LoadTables();

// Writes `rows` into a new SQLite database at `path` (the target's tables, from `sqliteSchema`), in one transaction.
// The file is made as `path`.tmp and named `path` only once the transaction is committed, so a file at `path` is
// always a whole conversion. Throws (leaving neither file) when the file is there or a row does not go in.
void StageConverted(const std::string& path, const std::string& sqliteSchema, const Converted& rows);

struct LoadOptions {
    std::size_t batchRows = 500;
    // Stops (returns false) after this many batches: the tests' stand-in for a crash. Unset: to the end.
    std::optional<std::size_t> stopAfterBatches;
};

// Loads the staging file into `target`, as run `runId`, continuing from the phase and key endl_import_runs holds for
// it: rows of the phase's table past that key, and every row of the later tables, are deleted first. True when the
// run is finished ("done"); false when stopAfterBatches stopped it. Throws db::Error on a failed statement: the run's
// row then names the last finished batch.
bool LoadStaged(db::Connection& target, const std::string& stagingPath, const db::ImportRun& run,
                const LoadOptions& options, long long finishedAt);

// Every endl_ table of a MariaDB database as INSERT statements (the form verity-dbtool export writes), into the new
// file `path`: the import's backup before its first write. Throws when the file is there or cannot be written.
void BackupMysql(db::Connection& target, const std::string& path);

} // namespace verity::import
