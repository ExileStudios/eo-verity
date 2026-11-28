# SQL built from client data (ADAPTATIONS.md A-SQLTEXT)

The original builds every statement as text. This is every statement it builds from data a client sends, with the
path the data takes, what restricts it, and whether a client can change the statement [code: Packets.cpp,
Players.cpp, Mysqlcontrols.cpp of the archive's 0.0.28 GameServer]. Numbers (`IntToStr`, ids, amounts) and the
server's own text (dates, its IP addresses, its hashes) are left out: a client cannot make them leave a literal.

Two filters of the original appear below:

- `Db_SanitizeString` deletes `' % [ * ] ( , ) & { # } " : ; = / \`, the bytes 0xC8 and 0xFF, and lowers the case;
- `Mysql_SanitizeString` keeps the letters and the space only, and lowers (or raises) the case.

Neither backend runs a second statement after the first (Boost.MySQL's `multi_queries` is off; the SQLite backend
prepares the first statement only), so an unfiltered value can rewrite its one statement's `WHERE` or `VALUES`, but
not add another statement.

| request | data | filter | statement | exploitable |
|---|---|---|---|---|
| LOGIN REQUEST | account, password | `Db_SanitizeString` | `SELECT ... WHERE account = '...'` | no |
| ACCOUNT REQUEST | account | `Db_SanitizeString` | `SELECT ... WHERE account = '...'` | no |
| ACCOUNT CREATE | account, password, real name, location, email, two serials | `Db_SanitizeString` (the password is then mirrored, or hashed: A-PWHASH) | `SELECT` by account, then `INSERT INTO endl_accounts` | no |
| ACCOUNT AGREE (password change) | account, old and new password | `Db_SanitizeString` | `SELECT` by the session's account id, `UPDATE ... SET password` | no |
| CHARACTER CREATE | name | 4 to 12 letters (`IsAlphabeticText`; anything else bans for 4 hours) | `SELECT ... WHERE name = '...'`, `INSERT INTO endl_characters` | no |
| GUILD NEW (check), then the create | tag, name, description | `Db_SanitizeString`, then `Mysql_SanitizeString` for the tag and the name | `SELECT ... WHERE name = ... OR tag = ...`, `INSERT INTO endl_guilds` | no |
| GUILD REQUEST (join check) | tag, name | `Db_SanitizeString` | `SELECT ... WHERE name = ... OR tag = ...` | no |
| GUILD PRIVATE, GUILD PUBLIC (members, info) | tag | `Db_SanitizeString` | `SELECT ... WHERE tag = '...'` | no |
| GUILD UPDATE (description, rank names) | text | `Mysql_SanitizeString` | `UPDATE endl_guilds SET description` / `rank1`..`rank9` | no |
| **GUILD REMOVE** (kick an offline member) | member name | **none** (`data.SubString(5, ...)`) | `SELECT ident_guild, ident_rank ... WHERE name = '...' AND ident_guild = ...`, then `UPDATE endl_characters SET ident_guild = '0' ... WHERE name = '...' AND ...` | **yes**: `x' OR ident_rank='5` kicks every rank-5 member at once (proved on the original's code, verity-flow sql), and a name that ends the condition early reaches characters outside the guild |
| **GUILD RANK** (rank an offline member) | member name | **none** (`data.SubString(6, ...)`) | `SELECT ... WHERE name = '...' AND ident_guild = ...`, then `UPDATE endl_characters SET ident_rank = N, rank = ... WHERE name = '...' AND ...` | **yes**: the same rewrite gives a rank (leader included) to any set of characters |
| LAW (marriage, divorce) | partner name | `Db_SanitizeString`, then `Mysql_SanitizeString` | `UPDATE endl_characters SET partner = 'DV-' WHERE name = '...'` | no |
| **the init packet** (an HGM's `$>` ban) | the hardware id | **none** (only its length is checked) | `INSERT INTO endl_banlist (...) VALUES (..., '<hdid>', 'perm-ban by HGM'` | **yes**: the original's statement lacks its closing parenthesis and never runs, but a hardware id can supply one and values of its own, so that ban of the player writes a ban-list row the player chose (the parenthesis is now there: A-BANROW) |
| the character save (logout, the periodic save) | title, partner, guild tag, guild name, rank name | from the database, through `Mysql_SanitizeString` on entering the game; or server text | `UPDATE endl_characters SET ...` | no in 1.0.0 (the 0.3 title of A-V03-ITEMS is escaped: see there) |
| everything else (bank, shops, chests, inventory blobs, spells, quests) | numbers | `IntToStr`, the server's own blobs of numbers | | no |

The three exploitable statements now pass the text through `verity::port::SqlText` (vcl/PortSql.cpp), MySQL's own
escapes for a backslash, a quote and a NUL byte. Any other text, which is all the original ever stored or matched, is
passed on unchanged; the fixed statements store and find exactly what the original did for it.
