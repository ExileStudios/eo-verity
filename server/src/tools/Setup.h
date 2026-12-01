// verity-dbtool setup (docs/server/EOSERV_IMPORT.md 9.1): a database ready for the server and for an import.
//
//   setup --sqlite PATH [--check]
//       a new database as init makes it, with the import tables; a database that is there already is checked and
//       left as it is (exit 0 when it is ready, 4 when it is not).
//   setup --mysql --user NAME [--host H] [--port P] [--database DB] [--user-host HOST] [--admin-user NAME]
//                 [--new-password-file FILE] [--check] [--write-config FILE]
//       as the admin user (its password from VERITY_SETUP_ADMIN_PASSWORD or VERITY_SETUP_ADMIN_PASSWORD_FILE):
//       refuses a server without DECODE (MySQL 8 and later), creates the database in latin1, every table the server
//       and the import use, and a user that may only SELECT, INSERT, UPDATE and DELETE in it. The user's password
//       comes from VERITY_DB_PASSWORD or VERITY_DB_PASSWORD_FILE, else it is generated and written to
//       --new-password-file (a new file, owner-only). Running it again changes nothing; a user that is there keeps
//       its password.
#pragma once

#include "db/Database.h"
#include "tools/import/Command.h"

#include <string>
#include <vector>

namespace verity::tools {

int Setup(const std::vector<std::string>& args, const import::Context& context);

// True when the server has the ENCODE()/DECODE() pair the original's login query calls (Packets.cpp): MariaDB and
// MySQL 5.x have it; MySQL 8 removed it. The function itself is tried, never the version string.
bool HasDecode(db::Connection& c);

// The refusal both setup and import-eoserv print for a server without DECODE (exit 4).
extern const char* const kNoDecodeMessage;

// A name setup puts into SQL as an identifier: [A-Za-z0-9_], 1 to 32 characters.
bool IsPlainIdentifier(const std::string& name);

// The [database] and [security] keys setup --mysql writes into a settings file with --write-config: only the keys
// that are missing, so an operator's own value is never changed. Returns the new text, and in `conflicts` each key
// that is there with another value than setup's.
std::string AddMissingSettings(const std::string& text, const std::vector<std::pair<std::string, std::string>>& keys,
                               std::vector<std::string>& conflicts);

} // namespace verity::tools
