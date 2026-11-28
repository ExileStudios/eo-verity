// verity-flow dbtool: verity-dbtool's export and import round trip, with accounts a live server made (A-PWHASH,
// A-SQLTEXT).
//
//   verity-flow dbtool --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>
//
// 1. A database made by verity-dbtool init (it has endl_accounts.password_hash) gets two accounts from a live server:
//    one created under [security] password_hash = legacy, one under argon2id. It is exported, and the dump imported
//    into a new database: verity-dbtool verify finds every row equal, the accounts' rows equal the source's column for
//    column (the legacy one with no hash, the argon2id one with its hash), and the new database exports to the same
//    dump.
// 2. The same dump as mysqldump writes it, without column lists, imports the same way.
// 3. A 1.0.0 database (no password_hash column) with an account made by a legacy server: its dump has no such column,
//    imports into a database without one, as before, and exports to the same dump.
// 4. The resume tokens (A-RESUME): a player enters the game over the WebSocket and drops, so the server holds a live
//    token for the window. The database is exported then: the dump leaves endl_resume_tokens out, imports, verifies
//    and exports to the same dump. The same dump with the token rows added, as 1.0.0's export and mysqldump write
//    them, imports too: the table is made and holds the rows, verify finds them, and an export leaves them out again.
//
// One PASS or FAIL line per check, and "dbtool flow: OK" last. Each database and dump is made in <root>/data and
// removed afterwards; listeners on 127.0.0.1 only, on proved-free high ports, the servers at below-normal priority
// (Server.h). Exit 0 when every check passes.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::dbtool {

int DbtoolFlow(const std::vector<std::string>& args);

} // namespace verity::flows::dbtool
