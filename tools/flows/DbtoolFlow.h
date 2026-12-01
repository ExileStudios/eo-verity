// verity-flow dbtool: verity-dbtool's export and import round trip, with accounts a live server made (A-PWHASH,
// A-SQLTEXT), and its imports from EOSERV, etheos and REOSERV.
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
// 5. The import from EOSERV (EOSERV_IMPORT.md 8, ADAPTATIONS.md A-IMPORTPW), with the synthetic source of
//    ImportSource.h: setup makes the target; every exit code of import-eoserv but 1 and 6 (D2's resume); --check,
//    --dry-run and a lossy import without --accept-loss leave the target's bytes as they were and make no backup; the
//    import writes its backup first and a second run changes nothing, and verify-import (10.3) finds the target equal
//    to the source mapped again, from the SQLite file and from a mysqldump of it. Then a server under argon2id: the
//    carried password logs in as typed ("Secret#1") and its lower-case form does not; that login stores the hash, the
//    next start-up deletes the carried row, the lower-case form logs in, and verify-import names the account the login
//    changed. set-password refuses a password given as an argument and takes one from stdin; ban-account's ban makes
//    the login refuse the account, unban-account lifts it. --merge (14.2) adds a second server's account after the
//    target's and verify-import --merge finds it; the first server again clashes on its names.
// 6. The same import into MariaDB, when VERITY_TEST_MYSQL=host:port names a throwaway server (VERITY_TEST_MYSQL_USER
//    and VERITY_TEST_MYSQL_PASSWORD: its admin): setup --mysql makes the database, the tables and a user with SELECT,
//    INSERT, UPDATE and DELETE only (--check before and after, a second run that changes nothing, --write-config), the
//    import loads as that user with its backup first, verify-import finds its rows there, and verity-server starts as
//    that user and logs the carried password in. With VERITY_TEST_MYSQL_CONTAINER (the server's container), the
//    target is set as an interrupted load leaves it: exit 6 until --resume finishes it. The database and the user are
//    dropped afterwards.
// 7. mysqldump sources, with VERITY_TEST_MYSQL_CONTAINER: EOSERV's install.sql (latin1 tables) with the synthetic rows
//    and REOSERV's MySQL migrations (utf8mb4) with rows of every kind are loaded into the server and dumped with
//    mariadb-dump (kDumpOptions, utf8mb4 and for EOSERV also latin1). Each dump's --check report has the same counts,
//    passwords and issues as the same rows read from SQLite; the REOSERV dump imports with --accept-loss (result
//    accepted, each loss marked accepted), its text in Windows-1252 and its password carried, and verify-import finds
//    it from the dump and from the SQLite file; without its SET NAMES header it is exit 2.
// 8. A CSV folder (csv:DIR), as an etheos database on SQL Server is exported: the etheos rows written as TABLE.csv
//    files have the same --check report as the SQLite file, and imported they are what verify-import finds from the
//    SQLite file. With PowerShell 7 (pwsh), the same rows go through Export-Csv -Encoding utf8BOM -UseQuotes AsNeeded,
//    the export the guide gives, and read the same way.
//
// One PASS or FAIL line per check, a SKIPPED line for a half its environment does not give, and "dbtool flow: OK"
// last. Each database and dump is made in <root>/data and removed afterwards; listeners on 127.0.0.1 only, on
// proved-free high ports, the servers at below-normal priority (Server.h). Exit 0 when every check passes.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::dbtool {

int DbtoolFlow(const std::vector<std::string>& args);

} // namespace verity::flows::dbtool
