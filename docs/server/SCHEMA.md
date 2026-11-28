# The database: endless_db on SQLite, as it was on MySQL

## Source and reconciliation

The tables come from the author's install script `db_install.sql`: a 2022 script, 7 tables, MyISAM, latin1. It is
parsed by `verity-gen-schema`, never run. The generated schema is `server/sql/schema.sqlite.sql`.

Every column was checked against the original units: the columns they read
(`Db_GetString`/`Db_GetInt`/`FieldByName`), the INSERT column lists and the `SET col = ...` assignments.

| table | used by the original code | finding |
|---|---|---|
| endl_accounts | yes | all 13 columns match; `lastvisit` is written by `Account_Login` (`DateString()`), never read |
| endl_banlist | yes | all 7 columns match; `executor`, `reason` are written by the ban command, never read |
| endl_characters | yes | 66 of 68 columns read or written; `alignment_evil` and `skillblob3` are in the script but no query uses them |
| endl_guilds | yes | all 21 columns match; `strength` ... `charisma` appear only in the guild queries' column lists |
| endl_server | yes | all 8 columns match (the status row the server rewrites every 10 s) |
| endl_wordfilter | yes | 1 column, matches |
| endl_classes | **no** | not referenced by any original query: a later addition. Kept in the schema so a dump of the 2022 database imports; the server never reads it |

No column the code uses is missing from the script. The computed names `exptotal`, `exphigh` and `members` are
aliases in the guild top-list query.

## MySQL's rules, kept on SQLite

The original ran on MySQL 4/5 in non-strict mode. The SQLite tables reproduce what that MySQL stored and compared:

| MySQL behaviour | how SQLite reproduces it |
|---|---|
| `CHAR(n)`: a longer value is cut to n bytes (non-strict, a warning only); padding spaces are stripped on read | an AFTER INSERT/UPDATE trigger stores `MYSQL_CHAR(col, n)`: n bytes, trailing spaces removed |
| latin1 `_ci` comparison: case-insensitive, trailing spaces ignored (`name = 'bob  '` finds `Bob`) | `COLLATE MYSQL_CI` on every CHAR column |
| integer columns: text is converted by its leading number, values clamp to the type's range | the trigger stores `MYSQL_INT(col, lo, hi)` (TINYINT -128..127, INT, INT UNSIGNED ...) |
| `DATE`: any delimiter accepted (`'2026/11/24'` from the original's `DateString()`), the time part of `NOW()` dropped, garbage becomes `0000-00-00` | the trigger stores `MYSQL_DATE(col)` as `YYYY-MM-DD` |
| `auto_increment` (MyISAM): ids never reused | `INTEGER PRIMARY KEY AUTOINCREMENT` |
| `ENCODE()` / `DECODE()` with the key `'eoeokeyendl'` (passwords) | the same functions, MySQL's algorithm (`server/src/db/MysqlCrypt.cpp`) |
| `LENGTH()` counts bytes | `LENGTH` replaced by a byte count |
| `NOW()` | local `YYYY-MM-DD HH:MM:SS` |
| `SHOW TABLE STATUS FROM endless_db` | answered from the catalogue: Name, Engine `MyISAM`, Row_format `Fixed` (all-CHAR tables), Rows (exact, as MyISAM) |
| `GROUP BY col DESC` (MySQL sorts the groups) | translated to a last `ORDER BY` key |
| backslash escapes in string literals | translated to standard literals |

Through BDE, the original read the values as follows, and `DBTables.hpp` reads them the same way:

- a NULL string reads as `""`; a NULL integer reads as 0;
- a string value ends at its first NUL;
- `AsInteger` of a text field is `StrToInt` (an `EConvertError` when it is not a number);
- a DATE reads as the MySQL ODBC driver's text, `YYYY-MM-DD`, not through `ShortDateFormat` (which the server sets to `yyyy/mm/dd`): oracle run E's guild info reply carries `endl_guilds.signup` as `2026-11-24`; the zero date reads as `""`.

The tests are `SqliteDb.*` in server_tests.

## Passwords: the password_hash column

`[security] password_hash = argon2id` (CONFIG.md) needs one more column, which `verity-dbtool upgrade-schema` adds to an
existing database (it does nothing when the column is there):

```
ALTER TABLE endl_accounts ADD COLUMN password_hash VARCHAR(128) DEFAULT NULL
```

It is a separate column, not a widened `password`:

- `password` keeps its type (`CHAR(64)`, the ENCODE bytes) and the original SQL keeps reading it, so the legacy path
  is the original table plus one unused column;
- an account carries either its legacy value or its hash, never needs both, and the code can tell which it has;
- a server switched back to `legacy` still logs in every account that has a legacy value. Accounts made or migrated
  under argon2id have an empty `password` and cannot log in under legacy: that is the point of the hash.

A PHC string for the largest allowed parameters is about 100 characters; libsodium's limit is 127 (crypto_pwhash_STRBYTES
less the terminating NUL), hence 128. The column is plain ASCII (`$argon2id$v=19$m=...,t=...,p=1$salt$hash`).

`verity-dbtool migrate-passwords` hashes every legacy value at once. It writes a backup first (endl_accounts as a
script, to a file that must not exist yet), then for every account without a hash: `password_hash` = Argon2id of the
password (DECODE, then the original's mirror), `password = ''`. It prints counts only. `verity-dbtool restore-accounts`
puts the backup back. Keep the backup safe, or delete it: it holds the reversible values.

## Resume tokens: endl_resume_tokens

The seamless reconnect (ADAPTATIONS.md A-RESUME, PROTOCOL-EXT.md) keeps its tokens in a table of its own. The server
creates it at start-up when it is missing, on SQLite and on MariaDB/MySQL alike, and runs no `CREATE` when it is there,
so a MariaDB user that holds only SELECT, INSERT, UPDATE and DELETE is enough. It is not part of the original install
script, so the generated schema files leave it out:

```
CREATE TABLE IF NOT EXISTS endl_resume_tokens (token_hash VARCHAR(64) NOT NULL PRIMARY KEY,
  ident_account INT NOT NULL, ident_character INT NOT NULL, issued BIGINT NOT NULL, expires BIGINT)
```

- `token_hash` is the SHA-256 of the token, in hex. The token itself is never stored.
- `issued` and `expires` are seconds since the epoch.
- `expires` is NULL while the token's connection is in the game. It is set to the end of the window when the
  connection ends, or at the next start after a crash.

The server deletes expired rows at start-up, and every row when `[network] resume = off`. No original query reads the
table.

## Tools

    verity-dbtool init   data/endless_db.sqlite                 a new empty database (with password_hash)
    verity-dbtool import dump.sql data/endless_db.sqlite        rows from a mysqldump of endless_db (password_hash
                                                               when the dump has it)
    verity-dbtool verify dump.sql data/endless_db.sqlite        row for row, every table
    verity-dbtool export data/endless_db.sqlite out.sql         back to MySQL INSERT statements
    verity-dbtool upgrade-schema data/endless_db.sqlite         adds endl_accounts.password_hash
    verity-dbtool migrate-passwords data/endless_db.sqlite --backup accounts.sql
                                                               legacy passwords to Argon2id, after a backup
    verity-dbtool restore-accounts data/endless_db.sqlite accounts.sql
                                                               endl_accounts from that backup

For MySQL, give `--config config/verity.ini` instead of the file (run from the server folder; the settings file's
[database] and [security] are used, with the `VERITY_*` overrides).

A dump, backup or database a command needs that is not there is named in the message, and nothing is made: the command
exits with 5 for a file it reads (the dump, the backup, the database `export` and `verify` read) and with 4 for the
database it changes (`upgrade-schema`, `migrate-passwords`, `restore-accounts`).
