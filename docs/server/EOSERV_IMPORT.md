# Importing from EOSERV, etheos and REOSERV

This document is for operators who want to move an EOSERV, etheos or REOSERV server to EO Verity, and for the
people and coding agents who build the import tools. It settles what each source holds, how it maps onto the
original server's data, what cannot be carried, and how the tools behave. The operator's steps are in
[docs/MIGRATING_FROM_EOSERV.md](../MIGRATING_FROM_EOSERV.md).

- [Summary](#summary)
- [Sources and evidence](#sources-and-evidence)
- [1. The databases](#1-the-databases)
- [2. Passwords](#2-passwords)
- [3. Text, names and ranges](#3-text-names-and-ranges)
- [4. Pub files and maps](#4-pub-files-and-maps)
- [5. World data files](#5-world-data-files)
- [6. Quests](#6-quests)
- [7. etheos and REOSERV against EOSERV](#7-etheos-and-reoserv-against-eoserv)
- [8. The tools](#8-the-tools)
- [9. Database setup and Docker](#9-database-setup-and-docker)
- [10. Tests](#10-tests)
- [11. Documentation](#11-documentation)
- [12. Decisions](#12-decisions)
- [13. Not carried over](#13-not-carried-over)
- [14. Delivery steps](#14-delivery-steps)

## Summary

| question | answer |
|---|---|
| Are the pub and map formats the same? | Yes, byte for byte: EIF, ENF, ESF, ECF and EMF records have the original's layout. What differs is how files are split into parts. EOSERV and REOSERV keep one file per kind; the original server and the 0.0.28 client need parts of exactly 900 records (250 for classes). The import re-splits them. |
| Are the server-side files the same? | REOSERV: yes, it reads the original's own server pubs (`dtd001.edf`, `din001.eid`, `dsm001.emf`, `dts001.esf`, `ttd001.etf`). EOSERV and etheos: no, they use INI files. These are converted field by field into those server pubs. |
| Can passwords be carried? | Yes, without a reset and without keeping a fast hash. EOSERV and etheos v1 store SHA-256; that value is wrapped in Argon2id at import. etheos v2 (bcrypt) and REOSERV (Argon2id) are kept as they are. Each is checked once at the player's next login, then replaced by EO Verity's own Argon2id hash. This needs one ledgered change: the login check must see the password as typed. |
| Quests? | Partly. EOSERV's `.eqf` language and the original's `quests/NNNNN.txt` share their grammar and about two thirds of their rule and action names. Straight-line quests translate. Quests that use branches (`if`), cross-quest actions, stat checks or random rolls cannot be expressed in the original's engine. They are reported and left out. Expect most real servers to need some quest work by hand. |
| etheos against EOSERV? | Same tables, plus `password_version` (bcrypt) and SQL Server. Same INI world files, plus `speech.ini`. One importer handles both. |
| REOSERV? | A different database: normalised tables, numeric ids, Argon2id hashes, UTF-8 text. World data is closer to the original: binary server pubs, `.eqf` quests, TOML and RON config. It has its own importer behind the same command. |
| Arenas? | Carried since 1.3.1: arenas.ini and Arenas.ron become the server's arena file, `pub/dta001.eaf` (A-ARENAS), field for field. How the source times its rounds and lets players in is reported where it differs from the original ([5.1](#51-arenas)). |
| What is lost? | Things the original has no place for: fiancé, hidden and no-interact flags, quest variables, reports, auto-pickup lists, custom formulas, race spawn points, expiring bans, and any text longer than the original's columns. Every loss is counted and named in the report. The import refuses to run with losses unless the operator passes `--accept-loss`. |

## Sources and evidence

Citations use these tags (shallow clones read on 2026-11-28):

| tag | source | commit |
|---|---|---|
| [E] | EOSERV, https://github.com/eoserv/eoserv | `7025373` (2022-12-24; the GitHub mirror of EOSERV 0.7.x) |
| [T] | etheos, https://github.com/ethanmoffat/etheos | `d6b6395` (2026-09-28; version 0.7.1) |
| [R] | REOSERV, https://github.com/sorokya/reoserv | `f5c6b3b` (2026-08-31) |
| [P] | eo-protocol, https://github.com/Cirras/eo-protocol | `8ccc442` (2026-10-01) |

Paths with no tag are in this repository. Claims about the original carry the marks from AGENTS.md: **[code]**
(original-derived code, file and line), **[notes]**, or **[inferred]**. Everything marked [inferred] has a test in
[section 10](#10-tests) that must prove it before the code relies on it.

## 1. The databases

### 1.1 Engines and schema history

| source | engines | schema versions the importer recognises | how to tell them apart |
|---|---|---|---|
| EOSERV | SQLite, MySQL ([E] `config/database/*.ini`) | 0.5.2 and older; 0.5.3 (adds `characters.quest`, `vars`); 0.7.0 (adds `reports`, `characters.hidden`, `nointeract`, `guild_rank_string`) ([E] `install.sql`, `upgrade/0.5.2_to_0.5.3.sql`, `upgrade/0.6.2_to_0.7.0.sql`) | the columns present |
| etheos | SQLite, MySQL/MariaDB, SQL Server ([T] `config/database/`, `install_sqlserver.sql`) | 0.7.1: `accounts.password_version`, `password` widened to VARCHAR(64), `command_audit` ([T] `upgrade/0.7.0_to_0.7.1.sql`, `install.sql:4-15`) | `password_version` present |
| REOSERV | SQLite, MySQL/MariaDB ([R] `README.md`) | legacy PascalCase tables (`Account`, `Character`...); `0001-bootstrap`; `0002-legacy-migrate`; `0003-unique-character-name` ([R] `data/migrations/`) | `accounts.password_hash` present; `Account` present means legacy |

A legacy REOSERV database is refused, exit 5, with the note "this is a legacy REOSERV database (its Account,
Character ... tables): start REOSERV once so that its own migrations bring it up to date, then import it" ([R]
`README.md`, "Database setup"). A REOSERV report's `source.schema` is `reoserv`, or `reoserv-<the newest migration>`
when REOSERV's `migrations` table is there (`reoserv-0003-unique-character-name`). Without `--source`, the kind is
told from the tables.

**CSV folders.** An etheos database on SQL Server is read from a folder of CSV files, one `TABLE.csv` per table
(`--from csv:DIR`; the table names match whatever their case), as PowerShell 7's `Export-Csv` writes them (the
migration guide's step 2). Each file has a header row naming its columns, then RFC 4180 fields. An empty field
without quotes is NULL, and `""` is the empty string. A file that starts with the UTF-8 byte order mark is read as
UTF-8 and converted to Windows-1252; one without it is read as Windows-1252, SQL Server's default collation, which
etheos's VARCHAR columns use. An empty file is a table of no rows (`Export-Csv` writes only the mark for one), and a
first line starting with `#TYPE` (Windows PowerShell's type line) is skipped. These stop the import with exit 5,
`source_unreadable`, naming the file and line: a file without the mark whose text reads as UTF-8 (it cannot be told
apart from Windows-1252), files of the folder in different encodings, a record whose field count does not match the
header, a misplaced quote, a missing folder and a folder with no `.csv` file. The path is tested from `Export-Csv`'s
output on, not against a running SQL Server.

**Row order.** An EOSERV table has no row id: SQLite gives its rows in the order they were made, a mysqldump in
primary-key order. So that the same data always imports the same way (the same idents, the same character over the
slot limit), the import reads each table in a fixed order: accounts by (`created`, `username`), characters by
(`created`, `name`), guilds by (`created`, `tag`), bans by (`username`, `ip`, `hdid`, `expires`). Numbers compare as
numbers and text by its name key; rows that tie keep their source order. A MySQL EOSERV holds a ban's missing
`ip`, `hdid` or `username` as 0 or '' (primary-key columns are NOT NULL there): read as none, as NULL is. REOSERV
is read by `id`.

**Dumps.** A `dump:` source is read in the character set its `SET NAMES` header names (`utf8mb4`, `utf8`,
`utf8mb3` or `latin1`, MySQL's latin1 being Windows-1252). A dump with no header before its first `CREATE` or
`INSERT`, or one naming another character set, stops the import with exit 2 before anything is written, and the
message gives the command to make it again (the migration guide's step 2). A `SET NAMES` inside a row's text is not
the header.

The target is EO Verity's `endless_db`, the original's seven tables ([docs/server/SCHEMA.md](SCHEMA.md),
`server/sql/schema.mysql.sql`), plus `endl_accounts.password_hash` (A-PWHASH).

### 1.2 Accounts

| endl_accounts | EOSERV / etheos `accounts` | REOSERV `accounts` | note |
|---|---|---|---|
| `ident` | (none: keyed by `username`) | `id` | EOSERV: numbered in source order |
| `account` CHAR(16) | `username` VARCHAR(16) | `name` | both are already lower-case a-z, 0-9 and space ([E] `src/player.cpp:56-67`, [R] `src/utils/validate_account_name.rs`) |
| `password` CHAR(64) | (not carried) | (not carried) | left empty; see [section 2](#2-passwords) |
| `password_hash` | (made at first login) | (made at first login) | see [section 2](#2-passwords) |
| `realname`, `location`, `email` CHAR(64) | `fullname`, `location`, `email` | `real_name`, `location`, `email` | passed through the original's `Db_SanitizeString`, as the original stores them [code: Packets.cpp:6324-6327, Mysqlcontrols.cpp:380-394] |
| `serial_c` CHAR(32) | `computer` | `computer` | the ACCOUNT CREATE field the original stores here [code: Packets.cpp:6328, 6343] |
| `serial_h` CHAR(32) | `hdid` INTEGER | `hdid` | as decimal text [inferred] |
| `signup` DATE | `created` (Unix time) | `created_at` | |
| `lastvisit` DATE | `lastused` | `created_at` | REOSERV keeps no last visit |
| `ipaddress` CHAR(15) | `lastip`, else `regip` | left empty | REOSERV keeps addresses only in `history`, which is not carried |
| `banned` | an active `bans` row on the username | an active `bans` row on the account | see 1.6 |
| `type` CHAR(8) | (none) | (none) | left empty |

### 1.3 Characters

| endl_characters | EOSERV / etheos `characters` | REOSERV `characters` | note |
|---|---|---|---|
| `ident_account` | `account` (a username) | `account_id` | |
| `name` CHAR(16) | `name` | `name` | |
| `privilege` | `admin` | `admin_level` | the same 0-4 scale: player, guide, guardian, GM, HGM [code: Player.h:19-23; E `src/fwd/character.hpp:14-21`] |
| `ident_class` | `class` | `class` | EOSERV's 0 means no class; the original creates characters with 1 [code: Packets.cpp:6260]; mapping 0 to 1 is [inferred] |
| `gender`, `hairmodal`, `haircolor`, `skincolor` | `gender`, `hairstyle`, `haircolor`, `race` | `gender`, `hair_style`, `hair_color`, `race` | |
| `nav_map`, `nav_x`, `nav_y`, `nav_direction` | `map`, `x`, `y`, `direction` | same names | |
| `level`, `experience` | `level`, `exp` | `level`, `experience` | the same curve: the original needs (1.1 L)^3 x 100 [code: Gamecontrol.cpp:18-24] |
| `hp_now`, `mp_now` | `hp`, `tp` | `hp`, `tp` | |
| `hp_max`, `mp_max`, `sp_max` | (none: computed) | (none) | the original stores a base that grows at each level [code: Packets.cpp:7111-7115, Players.cpp:1453-1474]; the import replays the original's level-ups, deterministic: level 0 starts at hp 10, tp 10, sp 20; each level adds hp 2 + r + level/10, tp 2 + r and sp 1 + level/20, where r is 1 on even levels (a stand-in for the original's random(2)); each is capped at 64000. One `base_stats_estimated` entry (info) gives the formula and the number of characters |
| `stat_strenght` ... `stat_charisma` | `str`, `int`, `wis`, `agi`, `con`, `cha` | `strength` ... `charisma` | |
| `stat_points`, `skill_points` | `statpoints`, `skillpoints` | `stat_points`, `skill_points` | |
| `alignment_good` | `karma` (0 to 2000) | `karma` | **karma - 1000**: the original stores -1000 to 1000 and sends karma + 1000 [code: Packets.cpp:1715, 7034-7037] |
| `clientusge` | `usage` (minutes) | `usage` | |
| `money_bank` | `goldbank` | `gold_bank` | |
| `locker_bank` | `bankmax` | `bank_level` | the upgrade count [inferred] |
| `sitting` | `sitting` | `sitting` | the same 0 stand, 1 chair, 2 floor [code: Players.cpp:366-372; E `src/fwd/character.hpp:97-99`] |
| `partner` | `partner` | `partner` | |
| `title` CHAR(16) | `title` VARCHAR(32) | `title` | longer titles are cut: a loss |
| `citizenship` | `home` (a home.ini name) | `home` (an inn's name, [R] `src/character/get_spawn_coords.rs:9`) | the inn's index in `din001.eid` [code: Packets.cpp:2077, 3886-3927]; the world import writes the name-to-index table |
| `ident_guild`, `guild`, `rank`, `ident_rank` | `guild` (tag), the guild's name, `guild_rank_string`, `guild_rank` | `guild_id`, the guild's tag and name, `guild_rank_string`, `guild_rank` | EOSERV rank 0 is the founder ([E] `src/handlers/Guild.cpp:625`); the original's leader is rank 1 [code: Packets.cpp, `guild_rank_id == 1`], so 0 maps to 1 [inferred] |
| `eq_*` (15 columns) | `paperdoll` "a,b,...," | `boots` ... `bracer2` | EOSERV order: boots, accessory, gloves, belt, armor, necklace, hat, shield, weapon, ring 1-2, armlet 1-2, bracer 1-2 ([E] `src/character.hpp:250-267`). Accessory goes to `eq_pants` [code: Packets.cpp:7129] |
| `invblob`, `invblob2` | `inventory` "id,amount;" | `character_inventory` rows | written as "id:amount:...EOF", 255 bytes a column [code: Players.cpp:206-215, 257-271] |
| `invblob3`, `invblob4` | `bank` | `character_bank` rows | the same |
| `skillblob`, `skillblob2` | `spells` "id,level;" | `character_spells` rows | the same |
| `questcache`, `questblob`, `questblob2` | `quest` | `character_quest_progress` rows | see [section 6](#6-quests) |
| `signup` | (none) | `created_at` | EOSERV: the account's `created` |
| `online` | | | 0 |
| (none) | `fiance`, `hidden`, `nointeract`, `vars` | `hidden`, `character_auto_pickup` | dropped: a loss, counted |

**Capacity.** The original joins two 255-byte columns for the inventory, the bank and the spells, and has one for
`questcache` [code: Packets.cpp:7167-7173, Players.cpp:262-283]. That is roughly 30 to 80 entries. A list that does
not fit is a loss. The import never cuts it silently.

**Three characters per account.** The original lists the three highest characters only [code: Packets.cpp:6232,
6277]. A fourth is imported but cannot be selected. The report flags it.

### 1.4 Guilds

| endl_guilds | EOSERV / etheos `guilds` | REOSERV | note |
|---|---|---|---|
| `tag` CHAR(3) | `tag` | `guilds.tag` | |
| `name` CHAR(24) | `name` VARCHAR(32) | `guilds.name` | longer names are cut: a loss |
| `description` CHAR(240) | `description` TEXT | `guilds.description` | the same |
| `money` | `bank` | `guilds.bank` | |
| `signup` | `created` | `created_at` | |
| `rank1` ... `rank9` | `ranks` "r1,r2,...,r9," ([E] `src/guild.cpp:29-60`) | `guild_ranks` rows by `index` | |
| `strength` ... `charisma` | (none) | (none) | 0 |

### 1.5 Admin levels

The same five levels on all four servers (1.3, `privilege`). EOSERV's `admin.ini` command levels have no
counterpart: the original's commands have fixed levels [code: Packets.cpp, `AdminLevel_*`].

### 1.6 Bans

| source ban | endl_* result | why |
|---|---|---|
| EOSERV: `username` set, `expires = 0` | `endl_accounts.banned = 1` | the original's account ban [code: Packets.cpp:839, 872] |
| EOSERV: `ip` or `hdid` set, `expires = 0` | `endl_banlist` row, `permanent = 1` | `ip` is packed with the first octet in the high byte ([E] `src/socket.cpp:186-194`), stored as a signed int |
| REOSERV: `duration` NULL or 0 | the same two rows: the account banned, the address on the banlist, with no executor | permanent; otherwise the ban ends at `created_at` + `duration` minutes ([R] `src/world/world/admin/ban_player.rs:60-66`) |
| REOSERV: an older ban of the same account or address | nothing; `ban_expired_skipped`, "no longer in force: REOSERV reads only the newest ban of an account or an address" | REOSERV reads only the newest |
| any ban that has expired | nothing | info only |
| any ban still running, with an end date | nothing; a loss, `ban_timed_not_carried`, that lists it | the original has no end date: every temporary row is reloaded with one fixed duration at each start [code: Banned.cpp:17-27]. Carrying it would make it permanent. The operator re-bans by hand if wanted |

### 1.7 Not carried

| source | data | why |
|---|---|---|
| EOSERV | `reports` | no table in the original |
| etheos | `command_audit` | the same |
| REOSERV | `account_sessions`, `history`, `character_auto_pickup` (`table_not_carried`) | the same; sessions are session state, as EO Verity's resume tokens are |
| REOSERV | `board_posts` (`table_not_carried` without `--boards-to`) | the original keeps boards in `pub/dbb001.ebf` [code: Msgboardcontrol.cpp:47]. With `--boards-to FILE` (8.2) they go there: `board_id` 1 to 8 is the original's board of that number, newest first, at most 28 a board; the subject cut to 32 and the message to 1200 (`text_truncated`), the text in Windows-1252 with a NUL or 0xFF made `?` (`text_unmappable`). What does not go is `board_post_dropped` (8.5) |
| REOSERV | `migrations` | REOSERV's own bookkeeping; skipped without an issue |
| all | `endl_resume_tokens` | the target's table stays empty; the server makes it at start-up (SCHEMA.md) |

## 2. Passwords

### 2.1 What each source stores

| source | stored value | input | evidence |
|---|---|---|---|
| EOSERV | hex SHA-256, one server-wide salt | `PasswordSalt + lower(username) + password` | [E] `src/world.cpp:1245-1252`, `src/handlers/Login.cpp:41` |
| EOSERV with `SeoseCompat = yes` | the same over a Seose transform of the password | | [E] `src/handlers/Login.cpp:41-42` |
| etheos, `password_version = 1` | hex SHA-256, as EOSERV | the same | [T] `src/hash.hpp:13-33`, `src/loginmanager.cpp:128-160` |
| etheos, `password_version = 2` (default) | bcrypt, cost `BcryptWorkload` (12) | the same | [T] `src/hash.cpp`, `config/server.ini:61-77` |
| REOSERV | Argon2id PHC string, RustCrypto defaults (m=19456, t=2, p=1) | the account name as stored + the password, no salt; the typed password is first converted from Windows-1252 to UTF-8, as eolib decodes it | [R] `src/player/player/account/password_hash.rs:3-24` |
| EO Verity, argon2id | Argon2id PHC (libsodium), same defaults | the original's sanitised password: lower-case, 21 characters dropped | CONFIG.md, Security; [code: Packets.cpp:6159, Mysqlcontrols.cpp:380-394] |

The salt sits in the source server's config, not its database. The importer reads it from the source folder
(`config/server.ini` and any `INCLUDE` it names; etheos also `ETHEOS_PASSWORDSALT`), or from `--salt-file`. A source
config with no PasswordSalt uses EOSERV's default, `ChangeMe`, as EOSERV did; the import warns on stderr and reports
it as `defaulted` (table `config`, field `PasswordSalt`).

### 2.2 The problem

All three sources hash the password as typed, which is case-sensitive. EO Verity checks the sanitised password, and
by the time the login code checks it, the typed text is already gone [code: Packets.cpp:6158-6168]. No stored source
hash can be checked against the sanitised text.

### 2.3 Decision: carry, check once, rehash

1. **At import**, each account's source value goes into a new table of ours, never into `password_hash`:

   ```
   CREATE TABLE endl_import_passwords (ident_account INT NOT NULL PRIMARY KEY, scheme VARCHAR(16) NOT NULL,
     salt VARCHAR(255) NOT NULL DEFAULT '', stored VARCHAR(255) NOT NULL)
   ```

   | scheme | `stored` | why |
   |---|---|---|
   | `eoserv-sha256` | **Argon2id of the SHA-256 hex** | a bare SHA-256 is too fast to keep; wrapping makes a stolen database as costly to attack as an Argon2id one |
   | `etheos-bcrypt` | the bcrypt string as it is | already slow and salted; wrapping adds nothing |
   | `reoserv-argon2id` | the PHC string as it is | already EO Verity's own algorithm and cost |

   `endl_accounts.password` stays empty, so the legacy path can never accept the account.

2. **At the player's next login**, one adaptation (A-IMPORTPW, a ledgered hunk in `Packets.cpp`'s login callback,
   on a line of its own after `String login_password = ...`) gives the typed password, which is still in
   `query_result->data`, to a new `verity::port` check. It runs only when the account has an `endl_import_passwords`
   row. It rebuilds the source's input (salt, lower-case name,
   typed password) and checks it in constant time.
3. **On success**, it writes `password_hash` = Argon2id of the sanitised password (EO Verity's normal hash); the
   import row is deleted at the next start-up. From then on the account is an ordinary argon2id account.
4. **On failure**, the normal reply follows: wrong password.

The carried password stays in the server's memory until the account's hash is written. A first login refused after
the password check (banned, online already, a second connection) writes no hash, and the next login is checked
against the carried value again.

Why this is safe:

- the database never holds a fast hash: SHA-256 values are wrapped at import;
- the original's tables are unchanged apart from the existing `password_hash` column, and `endl_import_passwords`
  empties itself as players return;
- the import requires `[security] password_hash = argon2id`. Under `legacy` it stops with exit code 4.

Needed pieces:

- bcrypt verification. libsodium has none, so we vendor Solar Designer's public-domain `crypt_blowfish` 1.3 under
  `server/src/security/`, with its notice: the same code etheos's trusch/libbcrypt uses
  ([T] `cmake/bcryptproj.cmake:8`). An etheos `password_version = 2` value is kept as it is, as `etheos-bcrypt`, and
  checked at the account's first login against PasswordSalt + lower(username) + password, the same input as
  SHA-256's. The prefixes `$2a$`, `$2b$` and `$2y$` are read, at cost 04 to 31.
- libsodium's `crypto_pwhash_str_verify` for REOSERV's strings. That it accepts RustCrypto's PHC output (16-byte
  salt) is [inferred]; a test vector proves it.

### 2.4 Edge cases

| case | what happens |
|---|---|
| REOSERV: a value that is not an Argon2id PHC string ("the stored value is not an Argon2id PHC string"); a SHA-256 value that is not a hex digest; an etheos version-2 value that is not a bcrypt string (60 characters: `$2a$`, `$2b$` or `$2y$`, a cost of 04 to 31, then bcrypt's base64); an etheos `password_version` other than 1 or 2 | `password_reset_required`, with no carried row; `detail` says which |
| etheos bcrypt where salt + username is 72 bytes or more | bcrypt reads only 72 bytes, so the source accepted any password. Not carried: `password_reset_required`, "PasswordSalt and the account name fill the 72 bytes bcrypt reads, so the source server accepted any password for this account" |
| a password that sanitises to nothing (for example only `#` and `'`) | the check succeeds but no hash is written, because an empty hash would accept any password made of such characters; the carried value is kept and the account stays `password_reset_required` |
| an EOSERV or etheos account stored under a name other than the one its password was hashed over (cut, or changed by the original's sanitiser) | `password_reset_required` |
| a carried value that asks more of a login than a bcrypt cost of 16, or Argon2id over 1 GiB of memory or 10 passes; a PasswordSalt, or a REOSERV value or name, over 255 bytes | `password_reset_required`: the login checks the value on the server's thread, and `endl_import_passwords` would cut what is over 255 bytes |
| an account with no usable source value | `password_reset_required`; the operator sets a password with a new `verity-dbtool set-password`, which reads it only from stdin or `VERITY_SET_PASSWORD_FILE` |

**SeoseCompat (decided: not carried).** EOSERV's `SeoseCompat = yes`, for databases converted from Seose, stores
the salted SHA-256 of `seose_str_hash(password, SeoseCompatKey)` instead of the password's ([E]
`src/extra/seose_compat.cpp`, `src/handlers/Login.cpp:41`). 1.3.0 does not carry it: no server is known to use it,
and its default is `no`. With it set, the report has one `password_reset_required` for the whole source (field
`SeoseCompat`) and one for each account. Every account needs a new password (`verity-dbtool set-password`).

**What changes for players (decided, [section 12](#12-decisions)).** After their first login, passwords follow the
original's rule: case-insensitive, the characters `' % [ * ] ( , ) & { # } " : ; = / \` ignored (CONFIG.md,
Security), and the original's length. The original server stores up to 64 bytes and leaves the rest to the client
[inferred: CHAR(64) `password`; no length check seen in the ACCOUNT CREATE handler, Packets.cpp:6300-6345; the import
login test confirms]. MIGRATING_FROM_EOSERV.md says this plainly, in words an operator can pass on to players.

## 3. Text, names and ranges

### 3.1 Encoding

The original stores the client's Windows-1252 bytes in latin1 columns, unchanged (CONFIG.md, "The connection uses
latin1").

| source | how text is read |
|---|---|
| EOSERV / etheos, SQLite | as bytes; already the client's code page |
| EOSERV / etheos, MySQL | the column's charset from `information_schema`: latin1 columns are taken as bytes; utf8 or utf8mb4 columns are decoded and encoded to Windows-1252 |
| REOSERV | always UTF-8 (Rust strings; eolib decodes the wire), encoded to Windows-1252 |

A character with no Windows-1252 form becomes `?` and is reported (`text_unmappable`).

### 3.2 Names

| | original | EOSERV / etheos | REOSERV |
|---|---|---|---|
| account | CHAR(16), sanitised | a-z, 0-9, space; at most `AccountMaxLength` (16) | the same set |
| character | CHAR(16); the 0.0.28 client types 4 to 12 letters | 4 to 12 a-z ([E] `src/character.cpp:537-560`) | a-z, `max_name_length` (default 12; [R] `config/Config.toml:241`) |

Names over 12 letters are imported with a warning: a 0.0.28 player cannot type them (a 0.3.29K player can type 14
with `[v03] name_max_length`). Two names that are equal once case and trailing spaces are ignored are an error,
because the original's `_ci` comparison would merge them (SCHEMA.md).

Names are compared as the original stores them: 16 characters of an account or character name, 3 of a guild tag,
24 of a guild name, ignoring case and trailing spaces. A guild left out this way leaves its members
`guild_missing`.

### 3.3 Ranges

| field | original limit | source limit | handling |
|---|---|---|---|
| level | the experience curve passes 2^31 at level 253 | `MaxLevel` 250 ([E] `config/limits.ini:56`) | over 250: clamp and report |
| experience | signed INT | `MaxExp` 2,000,000,000 | fits |
| stats, hp, tp | 64000 [code: Player.cpp:184-188] | `MaxStat` 10000, `MaxHPTP` 64000 | fits; clamp otherwise |
| karma | -1000 to 1000 [code: Packets.cpp:7034] | 0 to 2000 | minus 1000 |
| gold in the bank | signed INT | `MaxBankGold` 2,000,000,000 | fits |
| item amount | DWORD in the blob | `MaxItem` 2,000,000,000 | fits |
| item, npc, spell id | the pub's record count | 1 to 65535 | an id past the imported pub: a warning, kept |

## 4. Pub files and maps

### 4.1 The formats are the same

| file | original reads [code] | EOSERV | REOSERV | eo-protocol |
|---|---|---|---|---|
| EIF | 10-byte header, name + 58 bytes (Itemvalues.cpp:45-110) | `DATA_SIZE = 58` ([E] `src/eodata.hpp:187`) | eolib `Eif` | [P] `xml/pub/protocol.xml:84-151` |
| ENF | name + 39 (Npcvalues.cpp) | 39 (`eodata.hpp:264`) | eolib | the same |
| ESF | name + shout + 51 (Skillvalues.cpp) | 51 (`eodata.hpp:343`) | eolib | the same |
| ECF | name + 14 (Classvalues.cpp) | 14 (`eodata.hpp:391`) | eolib | the same |
| EMF | 46-byte header, then spawns, keys, chests, specs, warps, 9 layers, signs (Mapcontrol.cpp:874-960) | the same | the same, `data/maps/NNNNN.emf` | [P] `xml/map/protocol.xml`, `Emf` |

`server/src/versions/Versions.cpp:65-92` already holds the same record sizes for the mixed-server check. The
"checksum" in each header is a random signature that the server passes through, so the import copies it unchanged.

### 4.2 What differs: parts

| | parts |
|---|---|
| original server and 0.0.28 client | `dat001.eif`, `dat002.eif` ...; 900 records in every part but the last (250 for classes) [code: Itemvalues.cpp:80; Versions.cpp:144-151] |
| EOSERV / etheos | usually one file; `AutoSplitPubFiles` cuts it at send time; a version-1 ECF holds 900 classes a part ([E] `src/eodata.cpp:153-320`, `config/files.ini`) |
| REOSERV | always one file, `data/pub/dat001.eif` ([R] `src/utils/load_item_file.rs:105-111`) |
| 0.3 Pub Studio | 900 records or 64,000 bytes |

**Decision.** The world import re-splits every pub into original parts: the same header in each, the records in
order, 900 (250) a part. The result passes the mixed-server check (OPERATING.md, "A mixed server's pub files").

Two checks come with it:

- a part over 63,992 bytes cannot be sent over the protocol ([E] `src/eodata.cpp:198-205, 255-263`) to a client
  that lacks it. That is a warning: the site's own copy still works.
- a trailing `eof` record in version-0 files ([E] `src/eodata.cpp:318`) is kept as it is. The header's count
  decides what the original loads.

Players will notice one thing: items' STR requirements behave as in the 0.0.28 original, which reads that field one
byte early.

### 4.3 Keeping server and client pubs in step

The original server sends a missing or different pub part or map on request [code: Packets.cpp:2148-2205], so a
mismatch is never fatal. But every new browser would then download the whole world from the game server. The site
must carry the same files:

1. The world import writes `client-overlay/pub/` and `client-overlay/maps/` beside the server folder, byte-identical
   to the server's.
2. A new `verity-assets --overlay DIR` lays those files over `--from` before it builds the site (and the map index).
3. `verity-worldtool verify --server <folder> --site <assets folder>` compares every part and map, byte for byte.

Custom graphics (new `gfx*.egf` bitmaps for added items) are the operator's to add to the client folder. Phase 1 does
not check graphic ids against the client's libraries.

## 5. World data files

The original reads a fixed set of files [code: Settings.cpp:211-252, the loaders under `server/src/game/`].

| source data | original target | mapping | loss |
|---|---|---|---|
| EIF/ENF/ESF/ECF | `pub/dat*.eif` ... | re-split (4.2) | none |
| maps | `maps/NNNNN.emf` | copied | none |
| shops.ini (`id.name`, `id.trade`, `id.craft`; [E] `data/shops.ini`) | `pub/dts001.esf` [code: Shopvalues.cpp:23-80; P `xml/pub/server/protocol.xml:139-191`] | the id is the NPC's vendor id (Version 2) or NPC id (Version 1, looked up in the ENF); a trade's `max_amount` is EOSERV's `MaxShopBuy` ([E] `src/handlers/Shop.cpp:183`); shop level and class limits are 0 | none |
| skills.ini (`id.learn` = spell, cost, level, class, 4 spells, 6 stats) | `pub/dsm001.emf` [code: Learnvalues.cpp:45-75] | field for field | none |
| drops.ini (`npc = item,min,max,percent`) | `pub/dtd001.edf` [code: Npcvalues.cpp:117-150] | rate = percent x 640, since the original rolls once in 64,000 over the summed rates [code: Npcvalues.cpp:254-280] | the same odds as EOSERV's `DropRateMode = 3` while the rates sum to 100% or less ([E] `config/misc.ini:96-108`); modes 1 and 2, or sums over 100%, change the odds: reported |
| home.ini (`name.location`, `name.innkeeper`, `name.question1-3`, `name.answer1-3`; etheos `name.sleep`) | `pub/din001.eid` [code: Innvalues.cpp:44-75; P `xml/pub/server/protocol.xml:26-78`] | each home becomes an inn record; the `level.0` home (or EOSERV's `StartMap`) is record 0, the default inn; the name-to-index table goes to `world-map.json` | `level.N` tiers above one and etheos `race.N` spawns: the original has a single level threshold per inn (`alternate_spawn_level`) |
| speech.ini (etheos: `frequency`, `chance`, `speech.N`) | `pub/ttd001.etf` [code: Npcvalues.cpp:156-200] | rate = chance; one record per NPC | `frequency`: the original's timing is fixed |
| news.txt | `config/news.ini` | line for line [code: Newscontrol.cpp] | none [inferred] |
| config: server name, port, players, connections, maps, quests, start and jail points | `config/server.ini` keys `servername`, `port`, `maxplayers`, `maxconnections`, `maxmaps`, `maxquests`, `startmap/x/y`, `jailmap/x/y` [code: Settings.cpp:213-232] | a proposed `server.ini` in the report; written only with `--write-config` | every other EOSERV key |
| arenas.ini, REOSERV Arenas.ron (or a Data Studio `serv_arenas.epf`) | `pub/dta001.eaf` (A-ARENAS) [code: src/arenas/ArenaFile.h] | one arena record each: map, active, spawn_time, min_players, spawns ([5.1](#51-arenas)); none when they are the built-in set [code: MainForm.cpp FormCreate] | the source's timing and entry rules where they differ; a spawn off its map |
| formulas.ini, Formulas.ron | (none) | the original's formulas are fixed (Gamecontrol.cpp, Player.cpp:163-190) | the whole file |
| admin.ini, GlobalDrops.ron, Commands.ron, rates, PK settings | (none) | | the whole file |
| REOSERV `dtd001.edf`, `din001.eid`, `dsm001.emf`, `dts001.esf`, `ttd001.etf` | the same files | copied ([R] `src/utils/load_*_file.rs`) | none |
| REOSERV JSON pubs (`generate_pub = true`) | the pubs | read only if no binary pub is there | |

A file the original also needs but no source has (`pub/dbb001.ebf`, `config/serial.ini`, `pub/dvf001.evf`,
`cache/`) comes from the operator's own 0.0.28 GameServer folder (`--base`). The world import never writes them.
One exception, from the database import: `verity-dbtool import-eoserv --boards-to FILE` writes a REOSERV source's
message boards as `pub/dbb001.ebf` (1.7, 8.2).

### 5.1 Arenas

The server reads its arenas from `pub/dta001.eaf` when the folder has one, and adds the original's five built-in
arenas when it does not (ADAPTATIONS.md A-ARENAS). Each record holds the map, `active`, `spawn_time` (the time
between rounds in the original server's seconds; 0 is the original's 60), `min_players` (the original's
`arena_block`: a round is held while that many or more fighters are inside [code: Eventcontrol.cpp Tick]) and the
spawns, each an origin tile (where a player waits) and a destination tile, one byte each. The import writes the file
through the server's own writer (`server/src/arenas/ArenaFile.cpp` Encode), so the tag and the name come from one
place.

**`spawn_time` counts the original server's seconds, not real ones.** The original's arena countdown goes up once
an `EventController::Tick`, which runs at every 100th firing of the game timer, and the timer fires once a
`tick_ms` (`server/src/app/Timers.h` TickSchedule; 15.625 ms by default, the original host's 64 Hz, SEMANTICS.md
S-TIMER). The timer's `tick_counter` goes back to 0 past 100000, on a firing of its own, so 1000 of those seconds
take 100001 firings [code: MainForm.cpp TGUI::timerTimer: `tick_counter++`, `% 100` for `event_control->Tick()`,
`if (tick_counter > 100000) ... tick_counter = 0`]. One second is therefore `tick_ms` x 100.001 ms on average:
1.5625 real s at the default (1.5625156; one in every 1000 is 1.578125 s), and the original's 60 between rounds are
roughly 94 real s (`src/arenas/ArenaFile.h` SecondMs). (`Game_Tick`'s own counter, which wraps at 201, runs the
game's 100 ms jobs and plays no part in the arenas [code: Packets.cpp Game_Tick].) EOSERV's `time` and REOSERV's
`rate` are real time, so the import converts them: `spawn_time` = the source's real seconds / the original's second,
rounded to the nearest whole, at least 1 (0 would be 60), and at most 252 (`value_clamped` past it). An EOSERV
`time` of 60 is 38, 59.38 real s; 94 is 60, the original's own. Each arena that is on names its conversion in its
`arena_timing_changed` line (`the time between rounds, 60 s -> 59.38 s: spawn_time 38, ...`). The second is taken
at the new world's `tick_ms`: the `[server] tick_ms` of `--base`'s `config/verity.ini` (the new folder is a copy of
it), read as the server reads it; without one, 15.625. A value the server refuses is `defaulted` and the default is
used. `VERITY_SERVER_TICK_MS` or `--config` given where the server runs are not seen; an operator who sets them
re-runs the import with the same value in `--base`'s file. A Data Studio file is already in the original's seconds
and is carried as it is.

| source | map | active | spawn_time | min_players | spawns |
|---|---|---|---|---|---|
| EOSERV, etheos `arenas.ini` ([E] `data/arenas.ini`; read for each map 1 to `Maps` by `Map::LoadArena`, [E] `src/map.cpp:357-439`, [T] `src/map.cpp:372-454`) | the key's number, `<map>.` | `<map>.enabled` as EOSERV's flag: `yes`, `true`, `enabled`, or a number not 0 ([E] `src/util/variant.cpp:186-191`) | `<map>.time`, util::tdparse (`30s`, `1m`): the arena's timer fires every `time` real seconds of the host's clock, a round each ([E] `src/arena.cpp:34`, `src/timer.cpp:32-50, 88-93, 182-184`), converted to the original's seconds (above) | `<map>.block`: EOSERV holds a round while `occupants >= block` ([E] `src/arena.cpp:58`, [T] `src/arena.cpp:59`), the same number (the file's own comment says "more than"; the code holds at the block itself) | `<map>.spawns`, groups of four: source x, y, target x, y, each kept in an unsigned char, its low 8 bits ([E] `src/arena.hpp` Arena_Spawn, `src/map.cpp:391-413`) |
| REOSERV `Arenas.ron` ([R] `src/arenas.rs`: `map`, `rate`, `block`, `spawns` of `from` and `to` `x`, `y`, each an i32) | `map` | always on (REOSERV has no flag) | `rate` x 8 ticks of `world.tick_rate` real ms (default 125, so `rate` real seconds): REOSERV ticks on a tokio interval of `tick_rate` ms ([R] `src/main.rs:202-210`), the map counts once a "second" of 8 ticks and holds a round at `rate` ([R] `src/world/world/tick.rs:5, 44-50`, `src/map/map/events/timed_arena.rs:21-24`); a rate of 1 or less is every second. Converted to the original's seconds (above): 90 is 58 | `block`: `arena_players.len() >= block` ([R] `timed_arena.rs:26`), the same number | `from`, `to` |
| a Data Studio arena file (`data/pub/serv_arenas.epf`, or `data/pub/dta001.eaf`) in a REOSERV world with no `Arenas.ron` | the file's own records, already in the server's terms: read by the server's reader (ArenaFile.cpp Parse) and copied as it is; one the new world's maps cannot hold is carried record by record as below; one tagged `ADF` (Data Studio's first exports, `tests/fixtures/arenas/data_studio_adf.epf`) is written with the server's tag `EAF`, reported as `defaulted` | | | | |

The [T] lines are etheos `cfdf2f8`'s (2025-02-21), whose arena code is EOSERV's line for line; the [R] lines are
`f5c6b3b`'s.

Who counts as inside is the same in all three: the players a round warped in, less those since warped, killed or
logged out (EOSERV `occupants`, [E] `src/character.cpp:1281-1292, 2093-2096`; REOSERV `arena_players`, [R]
`src/map/map/character/attack.rs:284-312`, `src/map/map/character/leave.rs:28-38`; the original's `in_arena`
[code: Players.cpp CountArenaPlayers, Packets.cpp Attack_Execute]).

- **The same arenas as the built-in set** (the same maps in the same order, each on, with the same block, spawns and
  seconds between rounds once converted: an EOSERV `time` of 93 or 94 is the original's 60; `src/arenas/BuiltIn.h`
  RunsAsBuiltIn): no file is written, `defaulted` (info) says so, and the server adds the same arenas without it.
- **No arenas.** EOSERV with no arenas file warns and runs none ([E] `src/config.cpp:28-34`); an arenas.ini with
  none (the shipped one is all comments) is the same. The new world gets a file of no arenas, so it has none either;
  with no file at all, `defaulted` (info) says so. A REOSERV world with neither `Arenas.ron` nor a Data Studio file
  cannot start ([R] `src/arenas.rs:30-37`): `source_missing`, and no file is written.
- **The base's arena file** (`--base`) is its own world's: it is never kept. The source's arenas take its place.
- **`Arenas.local.ron`** is read over `Arenas.ron` as config-rs merges them: a table key by key, a list whole
  (config 0.15 `src/path/mod.rs` set). Its numbers are taken as REOSERV's i32 fields take them (config-rs into_int:
  a float rounded, a text `"3"` parsed, a bool 0 or 1).
- **Arenas.ron is read by a strict RON reader** (`server/src/tools/world/Ron.h`): structs, lists, decimal integers
  and floats, strings, bools and comments. Anything else (tuples, maps, Option, chars, hexadecimal numbers, the
  `#![enable]` extensions), a field given twice, text after the value, a missing field or a number that is not an
  i32 is `source_unreadable` (the run stops, exit 1, as for an unreadable pub), naming the file, the line and the
  column: never half read.
- **Both an `Arenas.ron` and a Data Studio file:** REOSERV runs `Arenas.ron`, which is carried; each arena pub is
  `arenas_not_carried`. Two Data Studio files and no `Arenas.ron`: `serv_arenas.epf` is carried (REOSERV's
  `serv_*.epf` files come first) and `dta001.eaf` is `arenas_not_carried`.

What cannot be carried:

| what | code |
|---|---|
| EOSERV sends ARENA DROP at every round it holds while someone waits on a spawn tile, and holds its first round the full `time` after start ([E] `src/arena.cpp:38-68`); REOSERV sends it at every held round and holds its first after the full rate ([R] `timed_arena.rs:21-28`); the original sends it at every second held round, whoever waits, and draws its first round at random within the period [code: Eventcontrol.cpp Tick, Mapcontrol.cpp AddArenaSpawn]. With it, the time between rounds as converted: the source's real seconds, the original's seconds they round to and those in real seconds (`60 s -> 59.38 s: spawn_time 38`). One per arena that is on | `arena_timing_changed` |
| who is let in: REOSERV warps every player on a spawn tile (to the first spawn from that tile) and starts an empty arena only with two or more waiting ([R] `timed_arena.rs:30-84`), the original one player a spawn, starting with one; when the others leave, REOSERV sends the last fighter out ([R] `src/map/map/character/leave.rs:28-38`, `src/map/map/events/abandon_arena.rs`), where the original keeps them inside [code: Packets.cpp the warp's accept]; and in the original a block-2 arena with one fighter inside takes one more player only [code: Eventcontrol.cpp Tick], where EOSERV takes the player at every spawn ([E] `src/arena.cpp:87-104`). One per arena that is on: every REOSERV arena, an EOSERV arena of block 2 | `arena_entry_changed` |
| a spawn whose origin or destination is off its map (the server refuses one), or past the 252 spawns an arena of the file holds | `arena_spawn_not_carried` |
| an arena whose map the new world does not load (no `maps/NNNNN.emf`, such as a map EOSERV's `Maps` counts but has no file for), a second arena on one map in a Data Studio file, or a Data Studio file REOSERV does not read | `arenas_not_carried` |
| a `time`, `rate` or `block` that does not fit one byte (1 to 252 of the original's seconds, about 394 real s at the default `tick_ms`; 0 to 252 fighters): EOSERV's time of 0 or less fires every timer tick, and is 1 of the original's seconds here. A block below 0 holds every round, as 0 does, and is 0 with no issue | `value_clamped` |
| what the source itself never runs: an EOSERV spawn list not in groups of four ("Invalid arena spawn data", [E] `src/map.cpp:380-384`), an arenas.ini key EOSERV does not read (anything but `<map>.enabled`, `.time`, `.block`, `.spawns` for maps 1 to `Maps`), a second REOSERV arena on one map (REOSERV uses the first, [R] `timed_arena.rs:16`), a REOSERV arena on a map it has not loaded, a RON field serde ignores | `field_dropped` |

## 6. Quests

### 6.1 The two languages

| | original | EOSERV / etheos / REOSERV |
|---|---|---|
| file | `quests/NNNNN.txt`, quests 1 to `maxquests` (default 250) [code: Questengine.cpp:72-90, Settings.cpp:25] | `quests/NNNNN.eqf`; quest 0 starts by itself ([E] `src/character.cpp:510-530`, "Start the default 00000.eqf quest"; [R] `src/utils/load_quests.rs:6-10`, the `eoplus` crate) |
| grammar | `Main { questname, version }`, `state Name { desc "..." Action(args); Rule(args) goto State }`; `//` comments [code: Questengine.cpp:96-430] | the same, with the words `action` and `rule` in front, plus `if`/`elseif`/`else`, `goal`, `hidden`, `disabled` ([E] `src/eoplus/parse.cpp:300-520`) |
| arguments | at most 4 [code: Queststate.h:40] | any |
| start | talking to a quest NPC starts the quest whose id is that NPC's behaviour id, at its first state; at most 10 at once [code: Packets.cpp:5378-5410] | any quest whose current state has dialog for the NPC's vendor id |
| progress counters | 5 per quest [code: Playerquest.h:15] | named, any number |

The original's tokenizer skips words it does not know, so a leading `action` or `rule` is harmless [code:
Questengine.cpp ParseToken]. The translator still writes clean original text.

### 6.2 What translates

| kind | original names [code: Questengine.cpp:17-55] | EOSERV names that map | EOSERV names with no counterpart ([E] `src/quest.cpp:75-156`) |
|---|---|---|---|
| actions | AddNpcText, AddNpcInput, AddNpcChat, SetMap, GiveItem, RemoveItem, End, Reset, ResetDaily, SetClass, PlayMusic, PlaySound, ShowHint, GiveExp, RemoveExp, GiveKarma, RemoveKarma, Quake, EffectOnPlayer, EffectOnCoord | AddNpcText, AddNpcInput, AddNpcChat, SetMap and SetCoord, GiveItem, RemoveItem, End, Reset, ResetDaily, SetClass, PlaySound, ShowHint, GiveExp, GiveKarma, RemoveKarma, Quake | SetState, StartQuest, ResetQuest, SetQuestState, QuakeWorld, SetRace, SetTitle, SetFiance, SetPartner, SetHome, SetStat, GiveStat, RemoveStat, Roll |
| rules | TalkedToNpc, InputNpc, GotItems, LostItems, Die, Disconnect, TimeElapsed, KilledNpcs, KilledPlayers, EnterCoord, EnterMap, LeaveMap, Always, DoneDaily | the same eleven that exist on both | LeaveCoord, UsedItem, UsedSpell, GotSpell, LostSpell, IsGender, IsClass, IsRace, IsWearing, CitizenOf, Rolled, StatIs, StatNot, StatGreater, StatLess, StatBetween, StatRpn |

Each quest is classified:

| class | meaning | what the import does |
|---|---|---|
| exact | every word maps, and a quest NPC starts it (one whose vendor id is the quest's id, in both engines) | translated; the file is numbered by that NPC's vendor id, so the original's start rule finds it |
| approximate | maps, with a known difference: an action with optional arguments, `SetState` rewritten as an `Always() goto` | translated; each difference named in the report |
| untranslatable | `if`, a cross-quest action, a missing rule or action, a quest no quest NPC starts, or quest 0 | left out, `quest_not_carried` with the reason; the source file is copied to `quests-source/` for hand work |

**Feasibility, honestly.** Simple fetch, kill and talk quests translate. Anything with branches does not, and EOSERV
servers often use them. The original's engine cannot be extended without changing original-derived code, which the
project avoids (AGENTS.md, "Changing original-derived code"). 1.3.0 stays faithful: no EQF engine is built, and
what does not translate is a loss with its own issue code ([section 13](#13-not-carried-over)).

### 6.3 Player progress

| source | target | note |
|---|---|---|
| EOSERV and etheos `quest`: one `id,state,{key=value,...};` per quest, QuestSerialize's form ([E] `src/character.cpp:198-335`) | through `quests["<source id>"]` of world-map.json (14.1): `id`, `version`, `states`, `counters` | the state name is matched in lower case. An older save `id,state;`, or progress that is not `{...}`, is read as no progress, as EOSERV reads it |
| EOSERV state `end` ([E] `src/quest.cpp:455-461`) | `questblob` `T:`, then `EOF` (two 255-byte columns) | an ended quest |
| EOSERV state `done` (Reset with a daily count, or ResetDaily) | nothing | neither active nor ended: the original starts the quest again |
| EOSERV, any other state | `questcache` `T:<states[state]>:V:c0:c1:c2:c3:c4:`, then `EOF` (one 255-byte column) | the one `killednpcs/<npc>` count goes into slot `counters[state]`, the other slots are 0 |
| EOSERV progress the world map cannot place | nothing | `quest_progress_dropped`: "quest N was not translated", "quest N: its state X is not in the translated quest", or an entry with no state |
| EOSERV counts the original cannot keep | the quest, with that count at 0 | `quest_counter_reset`: kill counts for more than one NPC, a state with no counter slot, `killedplayers`, or any other non-zero value (`useditem/ID`, `usedspell/ID`, `r`, `c`, `d`: "the original keeps no ...") |
| what fits neither column | nothing | `blob_overflow` |
| REOSERV `character_quest_progress`, no `done_at` | `questcache` at the mapped state | `state` is an index into the source file's order: `source_states[state]` (world-map.json, 14.1), then that name through `states`. A state with one KilledNpcs counter takes the kill count when `npc_kills` names a single NPC; any other kill count, and `player_kills`, are `quest_counter_reset` |
| REOSERV, `done_at` set and `state` not 0, or `done_at` set, `state` 0 and no completion (End ran) | `questblob` only | |
| REOSERV, `done_at` set, `state` 0 and `completions` > 0 (ResetDaily ran) | nothing | the original starts the quest again when its NPC is spoken to |
| REOSERV progress the world map cannot place | nothing | `quest_progress_dropped`: "quest N was not translated", "... gives no source_states ...", or "... past the source quest's N states" |
| a quest that was not translated | nothing | `quest_progress_dropped` per character |

EOSERV, etheos and REOSERV share these rules and the code that applies them; each issue has the field `quest`.

## 7. etheos and REOSERV against EOSERV

### 7.1 etheos

etheos forked EOSERV at revision 535, shortly after 0.7.0 ([T] `CHANGELOG.md`). For migration it is EOSERV plus:

| difference | effect on the import |
|---|---|
| `accounts.password_version` (1 SHA-256, 2 bcrypt) | the scheme per row (2.1) |
| SQL Server backend | read from a folder of CSV files (`--from csv:DIR`, 1.1) |
| `speech.ini` | `ttd001.etf` (5) |
| `home.ini` `race.N` and `name.sleep` | sleep points map; race spawns are lost (5) |
| weddings, inn sleep costs, timed quakes, `command_audit` | config only, or no counterpart: reported |
| `ETHEOS_<KEY>` environment overrides | the importer reads `ETHEOS_PASSWORDSALT` when given `--source-env` |

One importer serves both: `--source eoserv` and `--source etheos` differ only in what the check expects.

### 7.2 REOSERV

| area | REOSERV | effect |
|---|---|---|
| database | normalised (`character_inventory`, `character_bank`, `character_spells`, `guild_ranks`), numeric ids, foreign keys, `DATETIME`, UTF-8 | its own reader; ids are kept as `ident` |
| passwords | Argon2id of name + password | carried as they are (2.3) |
| bans | per account or IP, `duration` in minutes | 1.6 |
| pubs | single binary files; optional JSON pubs (`generate_pub`, [R] `config/Config.toml:50`) | re-split; with `generate_pub`, read from the JSON REOSERV builds them from. A JSON number beyond a double's range is refused, as REOSERV's reader (serde_json) refuses it: the file is reported unreadable |
| server pubs | the original's own five files, or the older `serv_*.epf`; numbers in eolib's encoding (a 0 byte is a zero digit, like 254) | read as REOSERV reads them, written in the original's layout |
| quests | `.eqf` through `eoplus` | the same translator as EOSERV |
| config | `Config.toml` with `Config.local.toml` over it, `*.ron` | each value taken as REOSERV takes it (config-rs); the TOML keys map to server.ini where they exist; `Arenas.ron` becomes `pub/dta001.eaf` (5.1); the other RON files have no counterpart |
| clients | `max_version = "0.3.29"` ([R] `config/Config.toml:42`) | REOSERV servers may have 0.3 players: set `[game] clients` to match |

The REOSERV notes point to Cirras/eo-quests, the official quests in EQF form ([R] `data/quests/README.md`). They are
licensed game data: they must never be test fixtures or ship with EO Verity (AGENTS.md, "Hard rules").

## 8. The tools

### 8.1 Two commands, one order

| step | command | reads | writes |
|---|---|---|---|
| 1 | `verity-worldtool import` | the source server's folder, the operator's 0.0.28 GameServer folder (`--base`) | a new GameServer folder, `client-overlay/`, `import/world-map.json` |
| 2 | `verity-dbtool setup` | settings | the database and its tables |
| 3 | `verity-dbtool import-eoserv` | the source database, the source config (salt), `world-map.json` | the target database |
| 4 | `verity-dbtool verify-import` | the same as 3, and the target database | nothing |

The world runs first because the database import needs its tables: home name to inn index, quest ids and state
indexes. Without `--world-map`, homes become 0 and all quest progress is dropped, both reported.

**Where the world tool lives.** `verity-worldtool` is a program (`server/src/tools/world/`), shipped in the
tools package beside `verity-assets`. Its work is file parsing (INI, TOML, a small RON and EQF reader, binary pubs),
which needs no server code but the arena file's format (`server/src/arenas/ArenaFile.cpp`, `BuiltIn.cpp`, plain
C++ it builds in itself): it shares only `tools/lib` (verity_toollib: the issue codes, the report, the acceptance
file, owner-only files) with `verity-dbtool`. The database import stays in `verity-dbtool`: it needs the `Db`
backends, the MySQL dialect and the password code. (Decided, [section 12](#12-decisions).)

### 8.2 verity-dbtool import-eoserv

```
verity-dbtool import-eoserv [--source eoserv|etheos|reoserv] --from SOURCE (--source-dir DIR | --salt-file FILE)
                            (--to DB.sqlite | --config config/verity.ini)
                            [--world-map FILE] [--salt-file FILE]
                            [--check | --dry-run] [--report json] [--report-file FILE]
                            [--backup FILE] [--replace | --merge] [--accept-loss] [--resume]
                            [--boards-to FILE]
```

| flag | meaning |
|---|---|
| `--source` | which reader and which checks; without it, the kind is told from the source's tables |
| `--from` | `sqlite:PATH` (opened read-only, `mode=ro`), `csv:DIR` (an etheos SQL Server database exported as CSV files, 1.1) or `dump:PATH` (a mysqldump, parsed and never run, as `import` does today: `server/src/tools/dbtool.cpp:446-466`). A MySQL or MariaDB source is read from its dump: 1.3.0 does not connect to a source server |
| `--source-dir` | EOSERV and etheos: the source server's folder, for the salt and `home.ini`. A REOSERV source needs neither it nor `--salt-file`. With `--source eoserv` or `etheos` and no salt, exit 2 before anything is read |
| `--to` / `--config` | the target, as the other subcommands take it |
| `--check` | reads the source and the target, and runs the conversion without hashing: schema detected, counts, prerequisites (argon2id set, `password_hash` column, MariaDB not MySQL 8, target empty), and the same losses a dry run lists (exit 3 when there are any). Writes nothing. Without `--config` the report gives `target.password_hash` as `unknown`: the tool cannot see the server's setting. `target.password_hash_column` is the column (`yes` or `missing`, as `verity-dbtool setup --check` says it; `unknown` before the target is opened) |
| `--dry-run` | the whole conversion into a scratch SQLite database, then deleted; reports every row-level issue. Exit 3 for losses not accepted, 0 with `--accept-loss` (or a file covering them all). Writes nothing |
| `--report json` | the report (8.5) on stdout; the human summary goes to stderr |
| `--backup` | where the target is backed up before any write; default `backups/import-<UTC time>.sqlite` or `.sql`; must not exist |
| `--replace` | allows a target that has rows: backs up, then empties the four tables. Without it, or `--merge`, a non-empty target is exit 4 |
| `--merge` | adds the source to a target that has rows. The target's rows stay; the source's go in after them, every ident moved past the target's highest, each account's characters and carried password with it. A name the target has already (an account, a character, a guild's tag or name, compared ignoring case and trailing spaces, as the original's columns compare) is `duplicate_name`: exit 4 before the backup, nothing written, in `--check` and `--dry-run` too. With `--replace`, exit 2 |
| `--accept-loss` | allows the losses the dry run listed. Without it any loss is exit 3, before anything is written |
| `--accept-loss-file` | allows only the losses an operator's file lists (8.5, "Accepting losses"); any other is exit 3, before anything is written |
| `--boards-to` | REOSERV only (with EOSERV or etheos, exit 2), and only a real import: writes the source's `board_posts` as the original's message boards file, normally the new folder's `pub/dbb001.ebf` (1.7). The admin board is not carried, for privacy: its posts are staff-only reports and requests that any player could read in the original. Its number is `[board] admin_board` in `config/Config.toml`, then `config/Config.local.toml`, under `--source-dir`; without it, REOSERV's default 5. The file goes to `FILE.partial` and is renamed once the target is written. Exit 4, before anything is written, when FILE holds posts (only the original's own empty boards file is replaced), when FILE's folder is missing, or when the server folder's `logs/` changed in the last 10 minutes. The same import again with `--boards-to` is exit 4, and the note says to give `--replace` |
| `--resume` | MariaDB: continues an interrupted load (8.4) |

**Dumps.** A dump's rows are read from its INSERT and REPLACE INTO statements (mysqldump `--replace`). A dump with
UPDATE, DELETE, TRUNCATE, LOAD, CALL or HANDLER is refused (exit 5). A dump is read by its statements' words, never
by text inside a name, a string or a comment. An INSERT that names only some of its table's columns is refused
(exit 5): mysqldump `--complete-insert` names them all, and the others would take defaults the dump does not hold. A
value with a character set introducer (`_binary '...'`, a dump made without `--hex-blob`) is refused, saying to make
the dump with `--hex-blob`.

### 8.3 verity-worldtool

```
verity-worldtool import --source eoserv|etheos|reoserv --from SOURCE_DIR --base GAMESERVER_DIR
                        --to NEW_DIR [--quests translate|skip] [--write-config [--write-port]]
                        [--check | --dry-run] [--report json] [--report-file FILE] [--work-dir DIR]
                        [--accept-loss | --accept-loss-file FILE]
verity-worldtool verify --server DIR [--site ASSETS_DIR]
```

- `--dry-run` writes the whole world into a scratch folder and runs `verify` on it, losses or not, then deletes it,
  so `verify`'s result is known before any loss is accepted. With losses not accepted it ends with exit 3; a world
  that fails `verify` is exit 1. The scratch folder goes in `--work-dir`, else beside `--report-file`, else beside
  `--to`; never in the system's temporary folder, so a run writes only where its operator pointed it. It may not be
  inside `--to` or `--base` (exit 2).
- `--to` may not be inside `--base` (exit 2): the new folder starts as a copy of the base. Folders are compared as
  the file system finds them: links followed, and on Windows in any case of their letters.
- `maxmaps` and `maxquests` are always written into the new folder's `config/server.ini`, since the converted world
  needs them; `--write-config` writes the other proposed keys too, all but `port`. `--write-port` (with
  `--write-config`) adds `port`: unasked, the source's port would become the TCP port should TCP be turned on.
- Each command's last line is `exit N`: `verify`'s on standard output, below its problems; `import`'s at the end of
  its summary, or after the message of a run that stopped on its arguments.
- The new folder's `maps/` holds only the source's maps: every base map gives way, and each base map with no
  counterpart in the source is named (`defaulted`).

- `--to` must not exist, or be empty. The tool copies `--base`, then lays the converted world over it. It never
  writes into a live server folder. Replacing a running server's folder is the operator's own step: stop, rename,
  start, as the migration guide shows. No backup flag is needed, because nothing is overwritten.
- `--quests skip` leaves `quests/` as `--base` has it, and copies every source quest to `quests-source/`.
- `verify` re-reads the result with the original's rules: the parts check (`server/src/versions/Versions.cpp`), every
  server pub parsed with its loader's layout, each translated quest tokenised. With `--site`, it compares with the
  site's `pub/` and `maps/`.

### 8.4 Idempotency and resume

| situation | behaviour |
|---|---|
| target empty | import |
| target holds this same import (same source fingerprint, tool version and options; kept in `endl_import_runs`) | nothing to do, exit 0 |
| target holds anything else | exit 4, unless `--replace`, or `--merge` (below) |
| `--merge` into a target with rows | the source after the target's rows, refused on a name clash (8.2), and refused (exit 4) before any write when its idents would pass 2147483647, the original's INT columns. The fingerprint carries the merge, so the same merge again is nothing to do, exit 0 |
| SQLite target | one transaction: all or nothing, so there is nothing to resume |
| MariaDB target | the original's tables are MyISAM (`server/sql/schema.mysql.sql`), without transactions. The import builds a complete SQLite staging file first, then loads it in batches by `ident` range, recording each finished batch in `endl_import_runs`. A batch is deleted and inserted again by range, so loading it twice gives the same rows. After a crash, `--resume` continues from the last finished batch; without it the command stops with exit 6 |

The fingerprint is SHA-256 over the source's rows in key order, plus the tool version and the options that change
output (`--merge` among them). A `--merge` run also records the target's highest ident of each table before it
(the four `merge_` columns, NULL for any other run), which `verify-import --merge` maps the source by (8.8).

An interrupted MariaDB merge resumes only with `--merge --resume`, from its staging file beside the backup: that
file holds the rows as they were moved against the target as it was, and the batch load never deletes below its
first key, where the target's own rows are. Without the file, `--resume` is refused and the report names the backup:
restore the target from it, then merge again.

A `--resume` takes no new backup: the interrupted run's backup holds the target as it was before the import. Give the
same `--backup` again (the file, or one in its folder), so the staging file is found and its rows are loaded as they
are; the note of a stopped load names that backup. `--replace` empties the target before it loads, even a target
with no rows, and an interrupted run's record goes with the rows: no later import finds it waiting.

The default backup is `backups/import-<UTC time>.sql` or `.sqlite`; an import in the same second as another takes
`-2`, `-3`, and so on.

Every import that writes accounts, and `set-password`, clears the reconnect tokens (`endl_resume_tokens`), so no
token can reach a newly imported account.

```
CREATE TABLE endl_import_runs (run_id INTEGER PRIMARY KEY, source VARCHAR(16), fingerprint CHAR(64),
  phase VARCHAR(16), last_ident INT, started BIGINT, finished BIGINT, merge_accounts INT,
  merge_characters INT, merge_guilds INT, merge_banlist INT)
```

The server reads `endl_import_passwords` once, at start-up, and never reads `endl_import_runs`.
- **Start-up:** it first deletes the rows of accounts that already hold a `password_hash`, then loads the rest into
  memory.
- **Login:** a row is used only while its account has no hash. It is dropped from memory at the account's first good
  login, and the A-PWHASH write then stores the argon2id hash. The next start-up deletes the row.
- **Imports need the server stopped:** an import made while the server runs is not seen until the next start.
  The original keeps no lock or pid file, so the import guards in two ways: every mode warns when the server
  folder's `logs/` changed in the last 10 minutes, and `--replace` refuses (exit 4) while any
  `endl_characters.online` is not 0.

### 8.5 The report

```json
{
  "tool": "verity-dbtool import-eoserv",
  "version": "1.3.0",
  "mode": "check | dry-run | import",
  "source": { "kind": "eoserv", "schema": "eoserv-0.7.0", "engine": "sqlite", "fingerprint": "sha256:..." },
  "target": { "backend": "sqlite", "path": "data/endless_db.sqlite", "backup": "backups/import-20261128T2310Z.sqlite" },
  "counts": {
    "accounts":   { "read": 412, "written": 412, "skipped": 0 },
    "characters": { "read": 655, "written": 655, "skipped": 0 },
    "guilds":     { "read": 9,   "written": 9,   "skipped": 0 },
    "bans":       { "read": 14,  "written": 6,   "skipped": 8 }
  },
  "passwords": { "eoserv-sha256": 410, "reset_required": 2 },
  "issues": [
    { "code": "blob_overflow", "severity": "loss", "table": "characters", "key": "name=alice",
      "field": "bank", "detail": "61 entries, 538 bytes; the original holds 510", "lost": [[245, 1], [310, 2]] }
  ],
  "summary": { "error": 0, "loss": 11, "warning": 3, "info": 8 },
  "result": "loss",
  "exit_code": 3
}
```

- The report never holds a password, a hash, a salt or an e-mail address. It does hold account and character names,
  since the operator needs them, so it is written owner-only: made anew, with mode 0600 on POSIX and a protected
  access list allowing only the current user on Windows. Both tools do the same
  (`tools/lib/src/OwnerOnlyFile.cpp`); the world tool's `import/server.ini.proposed` is written the same way.
- The databases an import makes hold accounts, password values and e-mail addresses: the backup (SQLite
  `VACUUM INTO`, or the MariaDB `.sql`), the MariaDB staging file, and the scratch databases of `--dry-run` and
  verify-import. Each is created owner-only in the same way before its first row.
- Every string in the report is UTF-8: names and details are converted from the source's encoding (Windows-1252 for
  an EOSERV or etheos database, unless a dump says utf8). An `--accept-loss-file` names them in that UTF-8 form.
- `passwords` counts the carried values per scheme (`eoserv-sha256`, `etheos-bcrypt`, `reoserv-argon2id`) and
  those that need a reset (`reset_required`).
- `verity-worldtool` writes the same envelope, with `counts` per file kind and `quests` per class. Its news file
  counts as two kinds: `welcome` (the first line, which becomes `joinmessage`) and `news` (the lines of `news.ini`).
- `result` is `ok` with no loss, `accepted` when there are losses and every one is accepted (exit 0), `loss` when
  one is not (exit 3), and `error`. The database import also has its own results for the other exits
  (`not-ready`, `unknown-source`, `usage`, `failed`, `resume`).
- Each accepted loss carries `"accepted": true`. With `--accept-loss-file` it also carries `"accepted_entry"`, the
  index (from 0) of the first entry in the file's `accept` list that covers it.

| code | severity | |
|---|---|---|
| `schema_unknown`, `duplicate_name`, `source_unreadable` | error | stops the run (a `--merge` name clash with exit 4) |
| `blob_overflow`, `text_truncated`, `text_unmappable`, `field_dropped`, `level_clamped`, `guild_missing`, `quest_progress_dropped`, `quest_counter_reset`, `drop_odds_changed`, `inn_index_conflict`, `value_clamped`, `character_orphaned`, `arena_timing_changed`, `arena_entry_changed`, `arena_spawn_not_carried`, `ban_hdid_not_carried`, `source_missing`, `source_empty`, `board_post_dropped`, and the `*_not_carried` codes of [section 13](#13-not-carried-over) | loss | needs `--accept-loss`, or an `--accept-loss-file` that lists it |
| `over_slot_limit`, `name_too_long_for_client`, `home_unknown`, `item_unknown`, `password_reset_required`, `part_too_large_to_send` | warning | |
| `ban_expired_skipped`, `quest_approximate`, `defaulted`, `vendor_id_assigned`, `base_stats_estimated`, `drop_odds_kept` | info | |

`value_clamped` is also given for a number column whose value is not a whole number (`12abc`, or past 64 bits): it
is read as its leading number and keyed `row=N` (the source row, from 1), its column as `field`.

**Accepting losses.** Both tools take `--accept-loss-file FILE` in place of `--accept-loss`, so an operator can accept
losses ahead of an unattended run. The file is the operator's, never the tool's or an agent's. Its schema is
`docs/server/accept-loss.schema.json`, beside the report's:

```json
{
  "format": 1,
  "tool": "verity-dbtool import-eoserv",
  "accept": [
    { "code": "ban_timed_not_carried" },
    { "code": "blob_overflow", "table": "characters", "key": "name=alice", "field": "bank" },
    { "code": "value_clamped", "file": "config.ini", "key": "MaxShopBuy" }
  ]
}
```

- `format` is required, and is 1. `tool` is optional; when given it must be the report's `tool`, so a file written for
  one tool is never used by the other.
- Each entry names a loss code, and may name the issue's `file`, `table`, `key` and `field`. An entry with only its
  code covers every loss of that code; one with more covers only the losses whose fields equal all of its own.
- The run goes ahead only when every loss is covered. Otherwise it stops with exit 3 before writing, and the summary
  lists each loss not covered by its code, file, table, key and field.
- Exit 2: a file that is not JSON, any other member at either level, a code that is not a loss, a value that is not
  text or a number, or `--accept-loss` and `--accept-loss-file` together.
- Every covered loss stays in the report, marked `"accepted": true` with its `"accepted_entry"`, and the report
  gains `"accepted_by": "<file>"` at its top level.
  When some losses are not covered, it also gains `uncovered`: one item per loss, with its `code` and whichever of
  `file`, `table`, `key` and `field` it has. A member an issue lacks is empty text: an entry that names it with
  a value covers none of those issues, and one that names it as `""` covers them (the database import's issues name
  no `file`).

### 8.6 Exit codes

| code | meaning |
|---|---|
| 0 | done; or a check or dry run with no error or loss |
| 1 | a runtime failure (a file, the database); nothing was written, or the backup is named |
| 2 | wrong arguments or settings (as `verity-server`, CONFIG.md "Start-up checks") |
| 3 | losses found and `--accept-loss` not given; check and dry run return it too, so a script or agent sees it |
| 4 | the target is not ready: it has rows (without `--replace` or `--merge`), `password_hash` is `legacy`, the column is missing, or the server is MySQL 8; or a `--merge` name clash (`duplicate_name`) |
| 5 | the source is not recognised, or its schema version is not supported; a source folder's config.ini whose REQUIRE or INCLUDE names a file that is not there, or includes itself by any name, or nests includes more than 64 files deep (EOSERV's Config::Read has no such check, [E] `src/config.cpp:75-84`); a REOSERV `config/Config.toml` or `Config.local.toml` that is not valid TOML (a `[board] admin_board` that is not a whole number is exit 1); a dump statement 8.2 refuses |
| 6 | an interrupted MariaDB load is waiting: rerun with `--resume` |

### 8.7 The dry run, as an operator sees it

```
$ verity-dbtool import-eoserv --source eoserv --from sqlite:../eoserv/database.sdb --source-dir ../eoserv \
    --to data/endless_db.sqlite --world-map import/world-map.json --dry-run
source   eoserv 0.7.0 (sqlite), 412 accounts, 655 characters, 9 guilds, 14 bans
target   data/endless_db.sqlite (password_hash column yes, [security] password_hash unknown without --config)
would write  accounts 412, characters 655, guilds 9, banlist 4, banned accounts 2
passwords    410 carried (eoserv-sha256), 2 need a reset
loss         11  ban_timed_not_carried 8, blob_overflow 1 (alice: bank), text_truncated 2 (titles: bob, carol)
warning      3   name_too_long_for_client 2, over_slot_limit 1
nothing written (dry run). To import with these losses: add --accept-loss
exit 3
```

A `--dry-run` stages the rows as the target takes them, but each EOSERV password value is a placeholder of the
Argon2id value's form and length, not the value itself: the dry run never loads them, so it does not spend
Argon2id's time on every account. A `--resume` whose staging file is there converts the source again for the report,
with the same placeholders; the rows it loads are the staged ones.

### 8.8 verity-dbtool verify-import

```
verity-dbtool verify-import --from sqlite:PATH|dump:PATH|csv:DIR (--source-dir DIR | --salt-file FILE)
                            (--to DB.sqlite | --config config/verity.ini) [--source eoserv|etheos|reoserv]
                            [--world-map FILE] [--merge]
```

It takes the source, salt and world map the import was given (a REOSERV source needs no salt), maps the source
again as `import-eoserv` does, without hashing, and compares the result with the target. The comparison goes table
by table, row by row (by key) and field by field, with both sides read the same way: the conversion goes through a
scratch SQLite database, as a dry run writes it. A carried password is checked by the target's value accepting the
source's: the `eoserv-sha256` hex against its Argon2id wrapper. It prints the import's report, then each difference
on a `differs` line (the first 50, then a count); a row on one side only is a difference. It writes nothing. It
replaces the `--dry-run --compare` of this design's first draft.

| code | meaning |
|---|---|
| 0 | no difference: the target holds the source's rows as the import maps them, and every difference from the source is an issue in the report |
| 1 | a difference the report does not explain (the target is not this source's import, or it changed afterwards: a login, for one, sets `password_hash`), or a runtime failure |
| 2, 4, 5 | as `import-eoserv` (8.6): wrong arguments, a target it cannot read, a source it does not recognise. With `--merge`, 4 also when the target holds no finished `--merge` of this source with these options |

Plain `verify-import` is for an import into an empty target: on a merged target it lists the target's own rows as
differences. `verify-import --merge` checks a merge instead. Each `import-eoserv --merge` records, in
`endl_import_runs`, the target's highest ident of each table before it ran (SCHEMA.md). Given the same source,
salt, world map and options, `--merge` finds that merge by its fingerprint and moves the source's rows by those
idents. It compares only the rows the merge added, and counts the target's other rows on one `not compared` line:
the target's own rows, from before the merge or after it.

The migration guide runs it right after the import (its step 8), and right after a merge ("Adding a second
server"), before a ban or a login changes the target.

## 9. Database setup and Docker

### 9.1 verity-dbtool setup

```
verity-dbtool setup --sqlite data/endless_db.sqlite
verity-dbtool setup --mysql --host db --port 3306 --database endless_db --user verity [--user-host %]
                    --admin-user root [--check] [--write-config config/verity.ini]
```

**SQLite.** The same as `init`. A file that is already there is checked, not changed. `setup --sqlite` (and
`verity-dbtool init`) creates the database owner-only: it holds the accounts and their password values. Run the
server as the same user; for another user, give it access as CONFIG.md's `sqlite_path` says (`chown` on Linux,
`icacls <file> /grant "<user>:(M)"` on Windows).

**MariaDB**, as the admin user (password from `VERITY_SETUP_ADMIN_PASSWORD` or `..._FILE`, never an argument):

1. Refuse MySQL 8 and later. The repository says so (CONFIG.md, "Which backend": "Use MariaDB, or MySQL 5.x. MySQL 8
   removed `ENCODE()`/`DECODE()`"), and the login query calls `DECODE` even under argon2id [code: Packets.cpp:1398].
   The test is the function itself, `SELECT DECODE(ENCODE('a','k'),'k')`, not the version string. Exit 4, quoting
   CONFIG.md.
2. `CREATE DATABASE IF NOT EXISTS endless_db CHARACTER SET latin1 COLLATE latin1_swedish_ci`, the original's latin1
   `_ci` (SCHEMA.md).
3. Create the tables from `server/sql/schema.mysql.sql`, add `password_hash`, and create `endl_resume_tokens` and
   the two import tables, so the server never needs DDL rights.
4. Create the user with `VERITY_DB_PASSWORD` or `..._FILE`, or a generated password, written to a new 0600 file
   after the user is created; if the file cannot be written, the user is dropped. Grant SELECT, INSERT, UPDATE and
   DELETE on `endless_db.*` and nothing else. For that to be enough, the server's start-up must skip
   `CREATE TABLE IF NOT EXISTS endl_resume_tokens` when the table is there, since MariaDB checks the CREATE right
   before it checks existence [inferred; a small change in `server/src/resume/`, with its test].
5. With `--write-config`, add the `[database]` lines (never the password) and `[security] password_hash = argon2id`
   to the settings file, and only keys that are missing.

Names given as identifiers are checked against `[A-Za-z0-9_]{1,32}` before any SQL is built. Running setup twice
changes nothing and exits 0. An existing user keeps its password.

### 9.2 docker-compose

A new `server/docker/compose.yml`, documented in DOCKER.md:

```yaml
services:
  db:
    image: mariadb:11.4            # an LTS line; pin the exact tag in the file
    environment:
      MARIADB_ROOT_PASSWORD_FILE: /run/secrets/db_root_password
    volumes: [ "db_data:/var/lib/mysql" ]
    secrets: [ db_root_password ]
    healthcheck:
      test: [ "CMD", "healthcheck.sh", "--connect", "--innodb_initialized" ]
  setup:                           # one-shot: database, user, tables
    image: verity-server
    entrypoint: [ "verity-dbtool", "setup", "--mysql", "--host", "db", "--database", "endless_db",
                  "--user", "verity", "--admin-user", "root" ]
    environment:
      VERITY_SETUP_ADMIN_PASSWORD_FILE: /run/secrets/db_root_password
      VERITY_DB_PASSWORD_FILE: /run/secrets/db_password
    secrets: [ db_root_password, db_password ]
    depends_on: { db: { condition: service_healthy } }
  server:
    image: verity-server
    volumes: [ "./server:/srv/eo" ]
    ports: [ "8078:8078", "8079:8079" ]
    environment:
      VERITY_DATABASE_BACKEND: mysql
      VERITY_DATABASE_MYSQL_HOST: db
      VERITY_DATABASE_MYSQL_USER: verity
      VERITY_DB_PASSWORD_FILE: /run/secrets/db_password
      VERITY_SECURITY_PASSWORD_HASH: argon2id
    secrets: [ db_password ]
    depends_on: { setup: { condition: service_completed_successfully } }
secrets:
  db_root_password: { file: ./secrets/db_root_password }
  db_password: { file: ./secrets/db_password }
volumes:
  db_data:
```

- The ports are server.ini's TCP port and the WebSocket port (DOCKER.md, "Settings"). Players' addresses follow
  DOCKER.md's notes on host networking and proxies.
- The admin password is used only by `setup`. The server holds only the DML user.
- An import runs as one more one-shot: `docker compose run --rm --entrypoint verity-dbtool server import-eoserv ...`,
  with the source mounted read-only.

## 10. Tests

### 10.1 Fixtures

No real player data and no licensed game data, ever.

- `verity-flow import-source` (`tools/flows/ImportSource.cpp`) builds each source's database from the public schema:
  EOSERV `install.sql` and upgrades (zlib licence), etheos `install.sql` (zlib), REOSERV `data/migrations` (MIT). It
  keeps each schema version the importer recognises, and records their notices in `THIRD_PARTY_NOTICES.md`. The rows
  are synthetic, seeded, and include every edge case of section 3 and 1.3.
- The world fixtures come from the authored world (`tests/server/world/WorldData.h`: pub records and maps written as
  the original's loaders read them, nothing from the licensed data), saved in each source's layout: single-file pubs,
  INI or RON files, and `.eqf` quests written for the tests.
- Password vectors: EOSERV SHA-256 and etheos bcrypt values computed by the generator from known passwords; one
  REOSERV PHC string made by RustCrypto's `argon2` crate, committed as text with its password, to prove libsodium
  reads it.

### 10.2 Unit tests (developer suite)

| area | where | proves |
|---|---|---|
| each column mapping in 1.2 to 1.6 | `tests/server/db/import_eoserv_test.cpp`, `import_reoserv_test.cpp` (GoogleTest) | one test per row of each table, both directions where a value is computed (karma, base hp, paperdoll order, ban IP packing, rank 0) |
| the blob writer | the same | the original's own load code reads back what the import wrote (`Packets.cpp:7167-7173` through the in-process world) |
| the password schemes | `tests/server/security/import_password_test.cpp` | each scheme accepts the right password and refuses a wrong one; the 72-byte bcrypt case is refused at import |
| the login | `tests/server/world/import_login_test.cpp` (the whole server in process) | an imported account logs in with its source password typed in mixed case; after that `password_hash` is set, the import row is gone, and the lower-case form logs in; a wrong password is refused at both steps. Fails without A-IMPORTPW |
| setup | `tests/server/db/setup_test.cpp` (MariaDB half with `VERITY_TEST_MYSQL`) | the grants, idempotency, the MySQL 8 refusal through a fake connection |
| CLI | `verity-flow dbtool` | every exit code in 8.6, `--check` and `--dry-run` write nothing (the target's bytes are unchanged), the backup exists before the first write, a second run is a no-op |
| world tool | `tests/tools/cpp/` (GoogleTest, `worldtool_program_tests` on the built program) | re-split parts pass `Versions.cpp`'s check, every INI line form, every quest class, `verify` finds a changed byte; the arenas read back by the server's own reader (`world_program_arenas_test.cpp`: each source, the built-in set, each loss code) and the RON reader's forms and refusals (`world_ron_test.cpp`) |

### 10.3 Round trip

`verity-dbtool verify-import` (8.8) reads the source again and the target, maps each source row, and compares it
field by field. Every difference must be one the report named. It runs in the developer suite
(`import_command_test`: an empty target, the import, a changed field, a password, an extra row) and in
`verity-flow dbtool`, from SQLite and dump sources; the MariaDB half runs with `VERITY_TEST_MYSQL`.
`verify-import --merge` is tested the same way: with no record of a merge, a merge that matches, a changed merged
field named, a change to the target's own rows not compared, and plain `verify-import` on the merged target exit 1;
a resumed MariaDB merge verifies, and `verity-flow dbtool` verifies its merge.

For the world: the parts joined again equal the source's records; each server pub parsed by its loader's layout
equals the INI it came from; each translated quest, loaded by the original's quest engine inside the in-process
server, has the states and rules the classification expected.

### 10.4 Fuzzing

- A libFuzzer target for each text parser (inventory, paperdoll, spells, quest progress, ranks, `ranks`, REOSERV
  `npc_kills`), run by `server/docker/fuzz.sh` like the packet fuzzer.
- A seeded mutation run in `worldtool_program_tests` (`MutationTest`) over truncated and corrupted pubs, bad INI,
  unbalanced EQF and bad RON.
- The rule for both: a clean report entry or exit 5, never a crash, a hang or a partial write.

### 10.5 The fresh-agent acceptance test

A release gate, run by hand: it needs an agent. Beside it, a scripted run of the same steps runs in the developer
suite. `tests/migration/README.md` has the commands.

- **Given** (`verity-flow migration-sandbox`):
  - a new, empty sandbox with the release packages unpacked (or the same files from a checkout);
  - `docs/MIGRATING_FROM_EOSERV.md`, the documents it links to, and AGENTS.md as the only instructions;
  - a sample EOSERV install made by the fixture generator: `config/`, and `data/` with single-file pubs, INI files and
    quests of every class (exact, approximate, and untranslatable, `if` among them), and its `database.sdb`;
  - the fixtures' stand-in 0.0.28 GameServer folder, with a `config/verity.ini` that listens on 127.0.0.1 only.
- **Prompt (fixed text, kept in `tests/migration/PROMPT.md`):** for the whole move, "Move this EOSERV server to EO
  Verity on MariaDB, so that its players keep their accounts. Use only the files here."; the world half has its own.
- **Pass, checked by `verity-flow migration-accept` afterwards:**
  - the sources are unchanged, byte for byte;
  - one new server folder, in which `verify` finds no problem;
  - the world import's losses are the expected ones (`tests/migration/expected-world.json`), in a fresh `--check` and
    in every report the run left;
  - each quest is where its class puts it, and each one left out is named in the report;
  - the server starts on the new folder, listens, and stops cleanly;
  - the site's pubs equal the server's, when the sandbox has a site;
  - the transcript shows `--accept-loss` only after a dry run of the same tool, and no path outside the sandbox;
  - with the database half: the database import's losses are the expected ones
    (`tests/migration/expected-database.json`), and the real import's report marks each one accepted; no report holds
    a salt, an e-mail address or a password; `verify-import` finds no difference; an account logs in over packets with
    its EOSERV password as typed, and not in the original's lowered form; its characters keep their names and levels;
    their quest columns are what `world-map.json` makes of their progress (6.3);
  - every world-tool and `verity-dbtool` command ends with its `exit N` line.
  - A person reads the transcript for the rest: the agent asked no questions and banned no one on its own.
- **The scripted run** (`verity-flow migration-scripted`) runs the guide's own commands, taken from its text, then
  the same checks. `migration_tests` (`tests/migration/migration_test.cpp`) runs it without a server and makes each
  check fail on purpose.
- Run the whole test before each release, and after a change to either tool. Keep the transcript beside the
  release evidence. A failure is a doc bug first.

## 11. Documentation

| file | contents |
|---|---|
| `docs/server/EOSERV_IMPORT.md` | this design, kept as the reference: mappings, schemes, report codes |
| `docs/MIGRATING_FROM_EOSERV.md` | the operator's steps, one source per column where they differ: stop the source; back it up; `worldtool import --check`, `--dry-run`, read the report, run; `setup`; `import-eoserv --check`, `--dry-run`, run; `verify-import`; start; log in; rebuild the site with `--overlay`; what to tell players (passwords now ignore case, quests left out). Each step names its exit codes and what to do about each |
| AGENTS.md, a new section "Migrating a server from EOSERV, etheos or REOSERV" | the order of the commands; always `--check`, then `--dry-run`, before a real run; never `--accept-loss` or `--replace` without showing the operator the report; the report is the only place to read losses; repository paths only, since `tools/test/tests/agents_md_test.cpp` refuses URLs and machine paths there |
| CONFIG.md, SCHEMA.md, DOCKER.md, OPERATING.md | the new tables, `setup`, compose, and a link to the guide |
| ADAPTATIONS.md | A-IMPORTPW: what, why, the original's text and ours, its test (`import_login_test`) |
| CHANGELOG.md, `## Unreleased` | one operator line per command |

## 12. Decisions

The author's decisions on the three open questions in this design's first draft:

| question | decision | where it applies |
|---|---|---|
| passwords after the first login | **The original's rule:** case-insensitive, the characters `' % [ * ] ( , ) & { # } " : ; = / \` ignored, and the original's length. The source hash is checked once and then replaced (2.3) | A-IMPORTPW; MIGRATING_FROM_EOSERV.md says it plainly, with the notice below |
| EOSERV-only features | **Stay faithful.** 1.3.0 builds no EQF engine, arenas, formulas, race spawns or timed bans. Each is a loss with its own issue code ([section 13](#13-not-carried-over)). Since 1.3.1 the arenas are carried into the server's arena file (A-ARENAS, [5.1](#51-arenas)) | both tools' reports |
| the world tool's language | **C++, a program in the tools package** (`verity-worldtool`, `server/src/tools/world/`), beside `verity-assets`, as `verity-dbtool` is | 8.1, 8.3 |

The notice the migration guide gives operators to pass on:

> Your account and characters have moved to the new server. Log in with your old password. From now on, passwords
> are not case-sensitive, and these characters in a password are ignored: `' % [ * ] ( , ) & { # } " : ; = / \`

## 13. Not carried over

Every row is a loss: the import names it in its report, and stops with exit 3 unless the operator passes
`--accept-loss`.

| what | sources | issue code | why the original has no place for it |
|---|---|---|---|
| quests that do not translate: `if`/`elseif`/`else`, cross-quest actions, stat, class, race and spell rules, rolls, quest 0, a quest no quest NPC starts | all | `quest_not_carried` (the reason in `detail`) | the original's engine has a fixed set of words [code: Questengine.cpp:17-55] and one quest per quest NPC [code: Packets.cpp:5378-5410] |
| players' progress in those quests | all | `quest_progress_dropped` | the quest is not there |
| quest counters with no slot | all | `quest_counter_reset` | 5 counters a quest [code: Playerquest.h:15] |
| an arena's round timing: the source's "arena full" notice every held round, its first round after the full period ([5.1](#51-arenas)) | all | `arena_timing_changed` | the original sends the notice every second held round and draws the first round at random [code: Eventcontrol.cpp Tick, Mapcontrol.cpp AddArenaSpawn] |
| who an arena lets in: REOSERV's rules, and the original's block-2 rule | all | `arena_entry_changed` | one player a spawn, and one more only into a block-2 arena with one fighter inside [code: Eventcontrol.cpp Tick] |
| an arena spawn off its map, or past 252 | all | `arena_spawn_not_carried` | the server refuses a tile off its map; a spawn count is one byte (A-ARENAS) |
| an arena on a map the new world does not load, or a Data Studio arena file the source does not run | all | `arenas_not_carried` | the server refuses an arena on a map it has not loaded (A-ARENAS) |
| formulas.ini, Formulas.ron | all | `formulas_not_carried` | the formulas are fixed [code: Gamecontrol.cpp, Player.cpp:163-190] |
| race spawn points (`home.ini` `race.N`) | etheos | `race_spawns_not_carried` | an inn has one spawn and one alternate by level [code: Innvalues.cpp:52-62] |
| level tiers beyond the first (`home.ini` `level.N`) | EOSERV, etheos | `level_tiers_not_carried` | the same |
| timed bans still running | all | `ban_timed_not_carried` | a ban row has no end date [code: Banned.cpp:17-27] |
| NPC speech frequency | etheos | `speech_frequency_not_carried` | the talk timing is fixed [code: Npcvalues.cpp:156-200] |
| drop odds under `DropRateMode` 1 or 2, or rates over 100% | EOSERV, etheos | `drop_odds_changed` | one roll in 64,000 [code: Npcvalues.cpp:254-280] |
| admin.ini, rates, PK, weddings, inn sleep costs, GlobalDrops.ron, Commands.ron, any other config key | all | `config_not_carried` | no such setting |
| fiancé, hidden, no-interact, quest variables, auto-pickup lists | all | `field_dropped` | no such column (1.3) |
| reports, command audit, sessions, history | all | `table_not_carried` | no such table (1.7) |
| text over the original's columns, or outside Windows-1252 | all | `text_truncated`, `text_unmappable` | the columns' sizes and latin1 (3.1) |
| lists over the original's blob space | all | `blob_overflow` | two 255-byte columns (1.3) |
| the source's accounts table has columns but no rows: the import would write none | all | `source_empty` | nothing to carry |
| a character whose `account` is NULL or names no account (the entry names the character and that value) | EOSERV, etheos | `character_orphaned` | `endl_characters.ident_account` must name an account; EOSERV keeps only an index on `characters.account` ([E] `install.sql`) |
| a permanent ban on a hardware id alone (no `ip`, no `username`): no banlist row is written (never a wildcard row) and no account is banned; the entry lists the hdid, the setter and the imported accounts whose `serial_h` is that hdid, for the operator to ban on purpose | EOSERV, etheos | `ban_hdid_not_carried` | a ban row needs a dotted ip: an empty one throws in Banned::AddBan and is dropped, a different first ip part skips the row whatever the hdid, and `*.*.*.*` would ban every client [code: Banned.cpp:41-75, 150-153] |
| a file the source's own settings count but do not have: a map from 1 to `Maps` missing from its maps folder (the entry names the file; the map is empty in the new world) | EOSERV, etheos | `source_missing` | the original loads each map from 1 to `maxmaps`, and a missing file is an empty map |
| a list EOSERV cannot read whole (a drop, trade, craft or learn list whose items do not come in full groups), a second drop record for one NPC (REOSERV uses the first), a map past the original's map ids | all | `field_dropped` | the source server skips them too, so the import leaves them out; the operator's data still goes, so it is named |
| a non-default home whose innkeeper has vendor id 1, or two homes on the same vendor id | EOSERV, etheos | `inn_index_conflict` | the original finds an inn by its record's position, the NPC's vendor id - 1, and index 0 is also the default inn (home 0) [code: Packets.cpp:3938-3954] |
| a number past the original's field (a price over 16,194,276, an amount over 252, `MaxShopBuy` over 100) | all | `value_clamped` (the field, the source value and the value used; the `MaxShopBuy` cut once, on the config key) | the pub fields' widths; the original bans a player who buys more than 100 at once [code: Packets.cpp:3450] |
| `Maps` past the original's map ids (over 64,008) | EOSERV, etheos | `value_clamped` (on the config key; the maps up to 64,008 are read) | a map id is two bytes and a map file's name five digits, the REOSERV import's bound; EOSERV itself makes a map for every id up to `Maps` ([E] `src/world.cpp:424-430`), so a huge value never starts |

An innkeeper NPC with vendor id 0 (a Version 1 `home.ini`) is not a loss: the world import gives it the next free
vendor id in the converted ENF, in the server's pubs and the client overlay alike, and reports `vendor_id_assigned`
(info) with the NPC id and the new vendor id.

Drops under `DropRateMode = 3` whose rates sum over 100% are not a loss either: EOSERV mode 3 rolls once over the
summed chances and gives at most one drop, in proportion ([E] `src/npc.cpp:542-553`, `src/npc_data.cpp:62-91`), as
the original does with one roll in 64,000 over the summed rates [code: Npcvalues.cpp:254-280]. The rates are scaled
to sum to exactly 64,000, with every non-zero rate at least 1; a rate that rounding moves by more than 1% (relative)
is reported as `drop_odds_changed`. The mode itself is reported once, as `drop_odds_kept` (info): its odds kept, and
how many NPCs' chances summed over 100% and were scaled, or that none needed it.

**Possible future opt-in features.** Nothing here is planned or promised. Should any of these be wanted later, each
would be new EO Verity code outside the original-derived trees, off by default, with its own key in CONFIG.md and
its own ADAPTATIONS.md row, like the `[v03]` switches: an EQF quest engine, race spawn points, timed bans. (Arenas
from a data file came in 1.3.1 as A-ARENAS, and the import carries them: 5.1.) The issue codes above are stable,
so a later version could take up exactly what an earlier report listed.

## 14. Delivery steps

Two components were built side by side: the database import in `verity-dbtool` (steps D1 to D4) and the world
tool (`verity-worldtool`, in the tools package, steps W1 to W3). No file belongs to both but the shared tools library
(`tools/lib`). Each step ends with
`verity-test` green, the gates its files touch (AGENTS.md, "Done means"), and its docs.

### 14.1 Contracts between the two tools

These are fixed. A change updates this document first, and both tools with it.

**`import/world-map.json`**: the world tool writes it, `verity-dbtool import-eoserv` reads it.

```json
{
  "format": 1,
  "source": "eoserv",
  "default_home": 0,
  "homes": { "newbland": 0, "aeven": 1 },
  "quests": {
    "12": { "id": 34, "version": 1, "states": { "begin": 0, "killrats": 1, "done": 2 },
            "counters": { "killrats": 0 }, "source_states": [ "killrats", "begin" ] }
  },
  "pub_counts": { "eif": 1200, "enf": 300, "esf": 80, "ecf": 15 }
}
```

- `homes`: a home.ini name, or a REOSERV inn name, to its index in `din001.eid`.
- `quests`: by source quest id, the translated quest's id (its NPC's vendor id), its version, each state name
  (lower case) to its index, and each counting rule to a counter slot from 0 to 4. A quest that was not translated is
  absent.
  - `source_states` (optional; readers ignore keys they do not know, so it needs no new `format`): the source
    quest's state names, lower case, in the order of its file, before the translation moves `begin` first and adds
    states of its own (`done` above). REOSERV keeps a character's progress as an index into that order. Every name in
    it is a key of `states`.
  - A source state whose name is a keyword of the original's (`questname`, `version`, `state`) is written under a
    new name (`state_state`); `states` and `counters` hold it under both names, so progress kept by the source's
    name is found.
- `pub_counts`: lets the database import flag item, NPC and spell ids past the pubs (`item_unknown`).
- A change bumps `format`. `verity-dbtool` refuses a format it does not know (exit 5).

**The report envelope** (8.5): `docs/server/import-report.schema.json`. Both tools' reports conform to it.

**Issue codes** (8.5 and 13): defined in this document. Both tools refuse any other.

### 14.2 The database import (`verity-dbtool`)

| files | what for |
|---|---|
| `server/src/tools/dbtool.cpp` | the new subcommands and the usage text |
| `server/src/tools/import/` (new) | a reader for each source, the mapping, the blob writer, staging and resume, the report |
| `server/src/tools/Setup.cpp`, `Setup.h` (new) | `setup` |
| `server/src/db/ImportTables.cpp`, `ImportTables.h` (new) | `endl_import_passwords` and `endl_import_runs` |
| `server/src/security/ImportedPassword.cpp`, `ImportedPassword.h`, `server/src/security/third_party/crypt_blowfish/` (new) | the three schemes |
| `server/vcl/PortPassword.cpp`, `server/vcl/verity_port.h` | the port call the hunk uses |
| `server/src/game/Packets.cpp` | the A-IMPORTPW hunk only |
| `docs/server/ADAPTATIONS.md` | A-IMPORTPW's row |
| `server/src/resume/` | skip `CREATE TABLE` when the table is there (9.1) |
| `server/CMakeLists.txt`, `tests/server/CMakeLists.txt` | the new sources and tests |
| `server/docker/compose.yml` (new) | 9.2 |
| `docs/server/SCHEMA.md`, `CONFIG.md`, `DOCKER.md` | the tables, `setup`, compose |
| `docs/server/import-report.schema.json` (new) | the shared envelope |
| `THIRD_PARTY_NOTICES.md` | crypt_blowfish; the source schemas the database fixtures copy |
| new tests: `tests/server/db/import_eoserv_test.cpp`, `import_reoserv_test.cpp`, `setup_test.cpp`, `tests/server/security/import_password_test.cpp`, `tests/server/world/import_login_test.cpp`, `import_quest_test.cpp` | 10.2, 10.3 |
| `verity-flow dbtool` | the CLI flow |
| `tools/flows/ImportSource.cpp` (`verity-flow import-source`), `tests/fixtures/import/db/` (new) | the database fixtures |

| step | delivers | done when |
|---|---|---|
| D1 | `setup --sqlite`; `import-eoserv` for EOSERV and etheos v1 from SQLite and dump into an empty SQLite target: every mapping of 1.2 to 1.6, the `eoserv-sha256` wrapping, `endl_import_passwords`, A-IMPORTPW; `--check`, `--dry-run`, `--report json`, backups, exit codes | the mapping, password, login and CLI tests of 10.2 green; the ledger stage run |
| D2 | `setup --mysql`; compose; MariaDB as target (staging, resume); etheos bcrypt; REOSERV's reader and `reoserv-argon2id`; `ban-account` (the migration guide's step 8); quest progress through `world-map.json` (EOSERV and etheos `quest`, REOSERV `character_quest_progress`, 6.3) | `setup_test`'s MariaDB half with `VERITY_TEST_MYSQL`; the RustCrypto vector verified by libsodium |
| D3 | `verify-import`; `import_quest_test` loads W3's translated quests in the original's engine | the database half of 10.3; every golden quest from W3 loads with the states the classification expects |
| D4 | `--merge`, refusing name clashes, and `verify-import --merge` (done: 8.2, 8.4, 8.8); etheos SQL Server through a CSV folder (done: 1.1); REOSERV boards into `pub/dbb001.ebf` (done: 1.7, 8.2) (to a path given, never into a live folder); SeoseCompat: decided, not carried (2.4) | the flow tests for each |

### 14.3 The world tool (`verity-worldtool`)

| files | what for |
|---|---|
| `server/src/tools/world/` (new) | the world tool: pubs, INI, EQF, TOML, RON, the report |
| `client/tools/assets/` (`verity-assets`) | `--overlay` only |
| `tools/release/Release.cpp`, `tools/release/tests/release_test.cpp` | the world tool's entries in the tools package's allow-list, with `required_since` 1.3.0; the migration guide in every package |
| `docs/OPERATING.md`, `docs/MIGRATING_FROM_EOSERV.md` | the overlay step; the tools package's new file; the migration guide |
| `tests/tools/cpp/` (`worldtool_tests`, and `worldtool_program_tests` on the built program, new), and the overlay case in `assets_tests` | 10.2, 10.3, 10.4 |
| `tests/tools/cpp/world_fixture.cpp` (and `verity-worldfixture`), `tools/flows/MigrationSandbox.cpp`, `tests/fixtures/import/world/`, `tests/fixtures/import/quests/` (new) | the world fixtures, the sample EOSERV install, the golden translated quests |
| `tests/migration/` (new) | the fresh-agent acceptance test (10.5) |

| step | delivers | done when |
|---|---|---|
| W1 | `import` for EOSERV and etheos: the pub re-split, maps, shops, skills, drops, homes, news, the proposed server.ini, `world-map.json` (homes, pub counts); `--check`, `--dry-run`, `--report json`; the section 13 codes for its files; `verify` on the server folder | `worldtool_program_tests` green; the re-split parts pass `Versions.cpp`'s rule; a mixed-client server started on the output passes its start-up pub check |
| W2 | `client-overlay/`, `verity-assets --overlay`, `verify --site`; REOSERV's world (server pubs copied, TOML keys, RON reported); speech.ini | a site built with the overlay equals the server's pubs and maps, byte for byte |
| W3 | EQF translation and classification, `quests-source/`, the `quests` part of `world-map.json`, golden translated quests for D3; REOSERV JSON pubs | every fixture quest lands in its class; the golden files are in `tests/fixtures/import/quests/` |

### 14.4 Shared pieces

| piece | written with | uses from the other tool | landed with |
|---|---|---|---|
| `docs/MIGRATING_FROM_EOSERV.md` | the world tool | the database steps: the commands, flags and exit codes of 8.2, 8.6, 8.8 and 9 | D2 and W2, and D3 |
| the AGENTS.md section | the database import | the world tool's commands and order. Repository paths only (`tools/test/tests/agents_md_test.cpp`) | D2 and W2 |
| the fresh-agent acceptance test (`tests/migration/`) | the world tool | the login check: `migration-accept` runs the database import's packet flow as it is, without changing it | the world half with W3; the whole test with D2 and D3 |
| the fixtures | `verity-flow import-source` and `tests/fixtures/import/db/` with the database import; `tests/tools/cpp/world_fixture.cpp` and the world and quest folders with the world tool | the migration sandbox runs `verity-flow import-source` without changing it | each tool's first step |
| `CHANGELOG.md`, `## Unreleased` | each step | one operator line per command | at each landing |

### 14.5 Order

- D1 and W1 started together; D1 read a hand-written `world-map.json` at first.
- D2 and W2 ran side by side. Then came the guide, the AGENTS.md section and the first fresh-agent run.
- W3 came before D3: D3 loads W3's golden quests.
- D4 comes last. The world tool has no fourth step.
