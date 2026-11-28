// The database side of [security] password_hash = argon2id (ADAPTATIONS.md A-PWHASH, docs/server/SCHEMA.md): the
// endl_accounts.password_hash column, and the offline move of legacy ENCODE values to Argon2id hashes that
// verity-dbtool upgrade-schema / migrate-passwords / restore-accounts run. Both backends; nothing here logs a password
// or a hash.
#pragma once

#include "db/Database.h"
#include "security/Password.h"

#include <cstddef>
#include <optional>
#include <ostream>
#include <string>

namespace verity::db {

// True when endl_accounts has the password_hash column.
bool HasPasswordHashColumn(Connection& c);

// Adds endl_accounts.password_hash (VARCHAR(128), NULL) when it is missing. True when it was added, false when it
// was there already.
bool AddPasswordHashColumn(Connection& c);

// Every row of endl_accounts as a restorable script: a comment line, "DELETE FROM endl_accounts;", then one MySQL
// INSERT per row (mysqldump escaping, one statement per line). The number of rows written.
std::size_t BackupAccounts(Connection& c, std::ostream& out);

// Runs a script made by BackupAccounts: endl_accounts becomes the backed-up rows again. The number of rows restored.
std::size_t RestoreAccounts(Connection& c, const std::string& script);

struct MigrationCounts {
    std::size_t accounts = 0;      // rows in endl_accounts
    std::size_t hashed = 0;        // legacy values turned into Argon2id hashes now
    std::size_t alreadyHashed = 0; // rows that had a hash already (left as they are)
    std::size_t noPassword = 0;    // rows with neither (left as they are; they cannot log in under argon2id)
};

// Every account with a legacy value and no hash: password_hash = Argon2id of the password (DECODE, then the
// original's mirror), password = '' (no reversible copy is kept). Needs the password_hash column.
MigrationCounts MigratePasswords(Connection& c, const security::PasswordPolicy& policy);

// A MySQL literal for one value of a result set: NULL, a bare number, or a quoted string with mysqldump escaping.
std::string MysqlLiteral(const std::optional<std::string>& value, FieldKind kind);

} // namespace verity::db
