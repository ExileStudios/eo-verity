# Moving a server from EOSERV, etheos or REOSERV

This guide moves a running EOSERV, etheos or REOSERV server to EO Verity, step by step. When it is done:

- the server runs on EO Verity;
- players log in with their old account names and passwords (the database steps, 5 to 9);
- their characters keep their items, gold, levels and positions (the same);
- the world comes along: maps, items, NPCs, spells, classes, shops, skill masters, drops, homes and news;
- quests come along where the original's quest engine can run them.

What does not come along is listed by name in the reports the two tools write, and nothing is lost silently. The
full list of what has no place in the original, and why, is in [docs/server/EOSERV_IMPORT.md](server/EOSERV_IMPORT.md),
section 13. That document is also the reference for every mapping and every issue code.

It is written for a server operator, and for an AI agent following AGENTS.md (see
[If you are an agent](#if-you-are-an-agent)).

> **Moving only the world.** The world steps (3, 4 and 11) work on their own. They make a new server folder with the
> source's maps, items, NPCs, spells, classes, shops, skill masters, drops, homes, news and quests. Accounts and
> characters need the database steps (5 to 9). A world-only move still makes the database in step 5, which the
> server needs to start, and leaves out steps 6 to 9; players make new accounts. That is a choice for the operator,
> not a fault in the steps.

## Before you start

You need:

| what | where it comes from |
|---|---|
| the EO Verity server package (`verity-server`, `verity-dbtool`, the example configs) | the release |
| the EO Verity tools package for your system (`verity-worldtool`, `verity-assets`) | the release |
| the EO Verity web package (the site's page), for step 11 only | the release |
| your own 0.0.28 GameServer folder (its `config/server.ini`, `pub/`, `maps/`, `quests/`) | your own copy; EO Verity never ships game data |
| your own 0.0.28 client folder, for the site's assets: step 11 only | your own copy |
| the source server's folder and its database | your server |

In the commands below:

| name | meaning |
|---|---|
| `SOURCE_DIR` | the source server's folder (read only, never changed) |
| `BASE_DIR` | your 0.0.28 GameServer folder (read only, never changed) |
| `NEW_DIR` | the new server's folder. It must not exist yet: the world tool makes it |
| `WORK_DIR` | a folder of your own for backups, reports and the dry run's scratch copy. Keep it outside `NEW_DIR` |
| `TOOLS` | the unpacked tools package (in a source checkout: a folder holding the built `verity-worldtool` and `verity-assets`). On Windows the programs are `verity-worldtool.exe` and `verity-assets.exe` |
| `SERVER` | the unpacked server package (in a source checkout: the build folder's `server/`) |
| `CLIENT_DIR` | your 0.0.28 client folder |
| `ASSETS_DIR` | the site's `assets/` folder, beside the web package's page |

Where the three sources differ:

| | EOSERV | etheos | REOSERV |
|---|---|---|---|
| `--source` | `eoserv` | `etheos` | `reoserv` |
| `SOURCE_DIR` holds | `config.ini` and the files it names | `config.ini`, the files it names and `speech.ini` | `config/Config.toml` and `data/` |
| its database | SQLite (`database.sdb` by default), or MySQL/MariaDB | SQLite, MySQL/MariaDB, or SQL Server (read from a CSV export, step 2) | SQLite, or MySQL/MariaDB |
| password salt | `PasswordSalt` in its config, read from `SOURCE_DIR` | the same, or `ETHEOS_PASSWORDSALT` | none needed |

Every command of both tools prints a summary and ends with the line `exit N`, whether it succeeds, fails or stops on
its arguments. Two cases differ: with `import-eoserv --report json`, standard output is the JSON report alone and
the `exit N` line ends standard error, after the summary; `--version` prints only the version. The exit codes:

| code | world tool (`verity-worldtool`) | database tool (`verity-dbtool import-eoserv`) |
|---|---|---|
| 0 | done; or a `--check` or `--dry-run` found no error and no loss left unaccepted | the same |
| 1 | something failed while running, or `verify` found a problem. `NEW_DIR` is put back as it was | something failed while running; nothing was written, or the message names the backup |
| 2 | a wrong argument: read the message and fix the command | the same, or a wrong setting |
| 3 | losses found and not accepted: no `--accept-loss`, or an `--accept-loss-file` that does not list them all. Read the report (below) | the same |
| 4 | `--to` is not empty | the target database is not ready: it has rows, `password_hash` is `legacy`, the column is missing, or the server is MySQL 8 |
| 5 | the source folder is not the kind `--source` names, or holds no settings the tool reads | the source database is not recognised, or its schema version is not supported |
| 6 | | a MariaDB load was interrupted: run the same command again with `--resume` |

## Step 1. Stop the source server

Stop it the way you always do, and keep it stopped until the end of step 9. If players keep playing during the
move, whatever they do after the database step is lost.

Tell your players first: the server is down for the move.

## Step 2. Back up the source

Neither tool ever writes to the source, but keep a copy anyway: it is your way back.

- Copy `SOURCE_DIR` to `WORK_DIR/source-backup/`. For a SQLite database this copy includes the database file.
- MySQL or MariaDB (EOSERV, etheos or REOSERV): dump the database. The database import reads a MySQL or MariaDB
  source only from this dump (`--from dump:WORK_DIR/source.sql`, step 6), so the source server is not touched again:

  ```
  mysqldump --single-transaction --default-character-set=utf8mb4 --hex-blob --no-tablespaces SOURCEDB \
      > WORK_DIR/source.sql
  ```

  On a MariaDB server the program may be called `mariadb-dump`; the options are the same.
  `--default-character-set=utf8mb4` matters: the import reads the dump's text in the character set its header
  (`SET NAMES`) names, and refuses a dump with no header (exit 2, step 6). utf8mb4 suits all three sources, EOSERV's
  latin1 tables too. `--hex-blob` only matters for a binary column someone added; keep it. Leave out `--compact` (it
  drops that header), `--xml`, and `--no-create-info` (the import takes each table's columns from its
  `CREATE TABLE`). mysqldump's default multi-row `INSERT`s are fine. `--no-tablespaces` lets a user without the
  PROCESS privilege make the dump.
- etheos on SQL Server: export each table to a CSV file. The database import reads the folder of files
  (`--from csv:WORK_DIR/source-csv`, step 6). In PowerShell 7 with the `SqlServer` module, from inside a new, empty
  folder `WORK_DIR/source-csv`, run the culture line once, then the export command after it for each table:
  `accounts`, `characters`, `guilds`, `bans` and `reports`, changing the table's name in both places. Run both in
  the same session or script. `HOST` is your SQL Server instance and `eoserv` its database:

  ```powershell
  [System.Threading.Thread]::CurrentThread.CurrentCulture = [cultureinfo]::InvariantCulture
  Invoke-Sqlcmd -ServerInstance HOST -Database eoserv -Query "SELECT * FROM [accounts]" -MaxCharLength 2147483647 |
    Export-Csv accounts.csv -NoTypeInformation -Encoding utf8BOM -UseQuotes AsNeeded
  ```

  Why each part is there:
  - The culture line: `Export-Csv` writes numbers in the session's culture, and some cultures write a different
    minus sign. The invariant culture writes them as SQL Server gives them.
  - `-MaxCharLength 2147483647`: inventory, bank and quest are `VARCHAR(MAX)`, and `Invoke-Sqlcmd` otherwise cuts
    every value at 4000 characters.
  - `-Encoding utf8BOM`: a file that starts with the UTF-8 byte order mark is read as UTF-8 and converted to the
    client's Windows-1252; a file without it is read as Windows-1252. `-NoTypeInformation` and
    `-UseQuotes AsNeeded` keep the file plain.
  - PowerShell 7, not Windows PowerShell 5.1: 5.1 writes ASCII and turns every other character into `?`.

  This path is tested from `Export-Csv`'s output on, not against a running SQL Server.

**Going back.** Until players play on the new server, start the source server again and nothing has changed for
it.

## Step 3. Check the world

```
TOOLS/verity-worldtool import --source eoserv --from SOURCE_DIR --base BASE_DIR --to NEW_DIR \
    --check --report json --report-file WORK_DIR/world-check.json
```

(Use `--source etheos` or `--source reoserv` for those servers, here and in every later step.)

`--check` reads and converts everything in memory, and writes nothing but the report. Read it:
[Reading a report](#reading-a-report).

| exit | what to do |
|---|---|
| 0 | go on |
| 2 | fix the command. A common one: `--base` must be a 0.0.28 GameServer folder, with `config/server.ini` and `pub/` |
| 3 | read the losses in the report. If you can live with them, go on; step 4 passes `--accept-loss` |
| 4 | `NEW_DIR` exists and is not empty. Choose a new path. The tool never writes into an existing folder |
| 5 | `--source` names the wrong kind (the message says which kind the folder is), or `SOURCE_DIR` is not the server's folder |

## Step 4. Convert the world

First the same run with `--dry-run`. It writes the whole world to a scratch folder, checks it with `verify`, and
deletes it. The scratch folder goes beside the report file (in `WORK_DIR` here); `--work-dir DIR` puts it in `DIR`
instead, and without either it goes beside `NEW_DIR`. It never goes to the system's temporary folder. The dry run
writes and checks the world even when there are losses, so you see `verify`'s result before you accept any. With
losses it then ends with exit 3 and the line "a real run needs --accept-loss"; exit 1 means the world as written
fails `verify` (the lines starting `verify:` say why), which accepting a loss would not fix.

```
TOOLS/verity-worldtool import --source eoserv --from SOURCE_DIR --base BASE_DIR --to NEW_DIR \
    --dry-run --report json --report-file WORK_DIR/world-dry-run.json
```

Then the real run. Add `--accept-loss` only if the report listed losses, and only after you have read them (or
`--accept-loss-file`, below):

```
TOOLS/verity-worldtool import --source eoserv --from SOURCE_DIR --base BASE_DIR --to NEW_DIR \
    --write-config --accept-loss --report json --report-file WORK_DIR/world.json
```

The exit codes are those of step 3. Exit 1 means the written world failed its own check: the lines starting
`verify:` say why, and `NEW_DIR` has been removed again.

**Accepting losses ahead of time.** In place of `--accept-loss`, `--accept-loss-file FILE` goes ahead only with the
losses `FILE` lists. Any loss it does not list stops the run with exit 3, before anything is written, and the summary
lists each one. The file is the operator's, written after reading a dry run's report:

```json
{
  "format": 1,
  "tool": "verity-worldtool import",
  "accept": [
    { "code": "quest_not_carried" },
    { "code": "config_not_carried" },
    { "code": "value_clamped", "key": "MaxShopBuy" }
  ]
}
```

- `format` must be 1.
- `tool` is optional. When given, it must be the report's `tool`, so a file meant for the world tool is never taken
  by the database import (`verity-dbtool import-eoserv`), which reads the same format.
- An entry names a loss code, and may name more of the issue's fields from the report: `file`, `table`, `key`,
  `field`. It covers every loss whose fields equal all of its own. So `{ "code": "quest_not_carried" }` accepts every
  quest left out, while the `value_clamped` entry above accepts only the `MaxShopBuy` cut.
- Any other member is refused, with exit 2.
- The report keeps every accepted loss, and names the file as `accepted_by`.

`NEW_DIR` now holds:

| path | what it is |
|---|---|
| everything from `BASE_DIR` | your 0.0.28 GameServer folder, copied |
| `pub/`, `config/news.ini` | the source's world, in the original's layout |
| `maps/` | the source's maps only. Every map from `BASE_DIR` gives way to the source's; the report names each base map the source has no counterpart for (`defaulted`), and each map the source's settings count but its folder lacks (`source_missing`) |
| `quests/` | each source quest the original's engine can run, translated into its language |
| `quests-source/` | the source quests that were not translated, and the approximate ones, as they were |
| `import/world-map.json` | homes, quests and pub counts for the database import (step 7) |
| `import/server.ini.proposed` | the `server.ini` keys the source's settings give (the list below) |
| `client-overlay/` | the world's client pubs and maps again, for the site (step 11) |

`maxmaps` and `maxquests` are always written into `NEW_DIR/config/server.ini`, since the new world needs them.
`--write-config` writes the other proposed keys too. Without it, copy the ones you want from
`import/server.ini.proposed` by hand. Each key is proposed only when the source gives it:

| key | from (EOSERV, etheos) | from (REOSERV) | written |
|---|---|---|---|
| `maxmaps` | `Maps` | the highest map id | always |
| `maxquests` | the highest translated quest id, at least the original's default (when a quest is translated) | the same | always |
| `servername` | `ServerName` | `sln.server_name` | `--write-config` |
| `joinmessage` | the first line of the news file | the same | `--write-config` |
| `maxplayers` | `MaxPlayers` | `server.max_players` | `--write-config` |
| `maxconnections` | `MaxConnections` | `server.max_connections` | `--write-config` |
| `startmap`, `startx`, `starty` | `StartMap`, `StartX`, `StartY` (when `StartMap` is set) | `new_character.spawn_map`, `_x`, `_y` | `--write-config` |
| `jailmap`, `jailx`, `jaily` | `JailMap`, `JailX`, `JailY` | `jail.map`, `jail.x`, `jail.y` | `--write-config` |
| `port` | `Port` | `server.port` | only with `--write-config --write-port` |

`port` is left out unless you add `--write-port`: the source's port would become the server's TCP port, should
TCP be turned on, without your choosing it.

`--quests skip` keeps your 0.0.28 folder's own quests instead, and copies every source quest to `quests-source/`.

## Step 5. Settings and the database

**World-only move:** do this step too: the server needs a database to start, even an empty one.

From inside `NEW_DIR`:

1. Make the folder the database goes in, `data/`. The server makes `logs/` and `cache/` itself when they are not
   there.
2. If `NEW_DIR/config/verity.ini` does not exist, copy the server package's example config there
   (`verity.example.ini`). It sets `[security] password_hash = argon2id`, which the import needs.
3. Make the database.

   SQLite:

   ```
   SERVER/verity-dbtool setup --sqlite data/endless_db.sqlite
   ```

   The database is made so that only you can read it: it holds the accounts and their password values. Run the
   server as the same user, or give the server's user access as `docs/server/CONFIG.md` says under `sqlite_path`.

   MariaDB (not MySQL 8: it lacks the functions the original's login uses). The admin password comes from
   `VERITY_SETUP_ADMIN_PASSWORD` (or `VERITY_SETUP_ADMIN_PASSWORD_FILE`), never from the command line. The new
   user's password comes from `VERITY_DB_PASSWORD` (or `VERITY_DB_PASSWORD_FILE`); without one, `setup` makes one
   and writes it to a new file that only you can read.

   ```
   SERVER/verity-dbtool setup --mysql --host DBHOST --port 3306 --database endless_db --user verity \
       --admin-user root --write-config config/verity.ini
   ```

   `--write-config` adds the `[database]` lines (never the password) and `password_hash = argon2id` to the settings
   file, and only the keys it lacks. Running `setup` twice changes nothing.

| exit | what to do |
|---|---|
| 0 | go on |
| 2 | fix the command or the setting it names |
| 4 | the database server is MySQL 8 or later: use MariaDB |

## Step 6. Check the database import

**World-only move:** leave this step out. Accounts and characters are not moved.

From inside `NEW_DIR`. `--from` names the source database:

| source database | `--from` |
|---|---|
| SQLite | `sqlite:SOURCE_DIR/database.sdb` (it is opened read only) |
| a dump from step 2 | `dump:WORK_DIR/source.sql` (read as text, never run) |
| MySQL or MariaDB | its dump from step 2: `dump:WORK_DIR/source.sql`. 1.3.0 does not connect to the source server |
| etheos on SQL Server | its CSV export from step 2: `csv:WORK_DIR/source-csv`, with `--source etheos` and the salt (`--source-dir SOURCE_DIR`) |

The target is `--to data/endless_db.sqlite` for SQLite, or `--config config/verity.ini` for MariaDB.

REOSERV: leave out `--source-dir SOURCE_DIR` in this step, and in steps 7 and 8. Its passwords need no salt, and its
homes and quests come from `import/world-map.json`. A REOSERV database from before its own migrations (`Account`,
`Character` ... tables) is refused with exit 5: start REOSERV once, so it brings its database up to date, then run
the import again.

REOSERV's message boards: add `--boards-to pub/dbb001.ebf` (the new folder's, `NEW_DIR/pub/dbb001.ebf`) and
`--source-dir SOURCE_DIR` to step 7, so that the import reads which board is the admin board. Run it after the
world tool (step 4) and before the new server has ever started. Each board keeps its newest 28 posts; the admin
board's posts are staff-only, so they are not carried. Both are `board_post_dropped` losses in the report. The
import refuses (exit 4) to write over a boards file that holds posts. If your 0.0.28 folder's own boards hold posts,
choose which to keep first: to keep REOSERV's, delete `NEW_DIR/pub/dbb001.ebf` before step 7; to keep your folder's,
leave out `--boards-to`.

```
SERVER/verity-dbtool import-eoserv --source eoserv --from sqlite:SOURCE_DIR/database.sdb --source-dir SOURCE_DIR \
    --to data/endless_db.sqlite --world-map import/world-map.json --check
```

`--check` looks at both sides and writes nothing: the source's schema and row counts, and whether the target is
ready. Then the dry run, which converts every row into a temporary file, lists every issue, and deletes the file:

```
SERVER/verity-dbtool import-eoserv --source eoserv --from sqlite:SOURCE_DIR/database.sdb --source-dir SOURCE_DIR \
    --to data/endless_db.sqlite --world-map import/world-map.json --dry-run \
    --report json --report-file WORK_DIR/db-dry-run.json
```

Read the report ([Reading a report](#reading-a-report)).

| exit | what to do |
|---|---|
| 0 | go on |
| 1 | read the message: a file or the database could not be opened |
| 2 | fix the command; or the salt was not found: pass `--salt-file FILE`, a file holding the source's `PasswordSalt`; or the dump "has no character-set header (SET NAMES)" or "was made over the X character set": make it again with step 2's command. Nothing was written |
| 3 | read the losses. If you can live with them, step 7 passes `--accept-loss` |
| 4 | the target is not ready. It has rows: use a new database, or `--replace` (which backs it up, then empties it). `password_hash` is `legacy` or the column is missing: see step 5. MySQL 8: use MariaDB |
| 5 | `--source` names the wrong kind, or the source's schema version is not one the import reads. A CSV folder that cannot be read (`source_unreadable`): the message names the file and line. Export that table again as step 2 shows |

Without `--world-map`, every character's home becomes the default inn and all quest progress is dropped; the
report says so.

## Step 7. Import the database

**World-only move:** leave this step out; there is nothing to import.

The same command without `--dry-run`. Add `--accept-loss` only if the dry run listed losses you have read:

```
SERVER/verity-dbtool import-eoserv --source eoserv --from sqlite:SOURCE_DIR/database.sdb --source-dir SOURCE_DIR \
    --to data/endless_db.sqlite --world-map import/world-map.json --accept-loss \
    --report json --report-file WORK_DIR/db.json
```

Before it writes anything, it backs up the target to `backups/import-<time>.sqlite` (or `.sql`), or to the file
`--backup` names. The exit codes are those of step 6, plus:

| exit | what to do |
|---|---|
| 0 | done. Running the same import again finds it already done and exits 0 |
| 1 | the message names the backup; nothing else changed on SQLite, which imports in one transaction |
| 6 | MariaDB only: a load was interrupted. Run the same command again with `--resume` |

## Step 8. Verify the import

**World-only move:** leave this step out.

Run it right after step 7, before anything else changes the database. From inside `NEW_DIR`, give it the same
source, salt, world map and target as step 7:

```
SERVER/verity-dbtool verify-import --source eoserv --from sqlite:SOURCE_DIR/database.sdb --source-dir SOURCE_DIR \
    --to data/endless_db.sqlite --world-map import/world-map.json
```

It maps the source again as the import does, and compares the result with the target table by table, row by row
and field by field. It writes nothing. It prints the import's report, then each difference that the report does
not explain, one per `differs` line. A ban (step 9) or a login (step 10) changes the target, so a later run shows
those changes as differences.

| exit | what to do |
|---|---|
| 0 | the target holds the source's rows as the import maps them: go on |
| 1 | read the message. A file or the database could not be opened, or the `differs` lines name what is not as the import maps it: the target is not this source's import, or it changed after step 7. Import again (step 7 with `--replace`, which backs the target up first) and verify again |
| 2 | fix the command: it takes step 7's flags, without `--accept-loss` and the report flags |
| 4, 5 | as in step 6 |

## Step 9. Ban on purpose what the import could not carry

**World-only move:** leave this step out. With no accounts moved, no source ban applies to anyone.

Two kinds of entry in the database report need your decision. The import never bans anyone by itself.

**Hardware-id bans (`ban_hdid_not_carried`, EOSERV and etheos).** A source ban on a hardware id alone, with no
address and no account, has no counterpart: the original's ban list needs an address, and the import does not guess
one. Each such entry in the report names the hardware id, who set the ban, and the imported accounts whose last
hardware id is that one.

For each account listed that you want banned, ban the account itself. With the server stopped, from inside
`NEW_DIR`, one account per command:

```
SERVER/verity-dbtool ban-account data/endless_db.sqlite ACCOUNTNAME
```

For MariaDB, name the settings file instead of the database: `verity-dbtool ban-account --config config/verity.ini
ACCOUNTNAME`. `unban-account`, with the same arguments, lifts a ban.

This is the same ban the original's own permanent account ban writes (`banned = 1`). A banned account is refused at
login. A hardware id can be shared, or changed, so look at each account before you ban it. Use the account name as
the report gives it.

| exit | what to do |
|---|---|
| 0 | done; an account that was already banned (or already not banned) is reported, and nothing changes |
| 1 | "no account NAME": check the name against the report |
| 2 | fix the command |
| 4 | a character is online: stop the server first |

Like the import, it warns when the server folder's `logs/` changed in the last 10 minutes: a sign the server may
still be running.

**Timed bans (`ban_timed_not_carried`).** A ban that was still running with an end date is not carried, because the
original's bans have no end date: carrying it would make it last forever. The report lists each one. Ban again with
`ban-account`, as above, any you want to keep for good.

**Accounts that need a new password (`password_reset_required`).** Passwords carry over: EOSERV's and etheos's
SHA-256 and etheos's bcrypt alike, and each player logs in with their old one. A few accounts cannot keep theirs;
the entry's `detail` says why. For example, the source stored no value the import can check, or, on etheos,
`PasswordSalt` and the account name are 72 bytes or more, so bcrypt never read the password and the source server
accepted any password for that account. Set a new one with `verity-dbtool set-password` and tell the player.

## Step 10. Start the server and log in

```
SERVER/verity-server --root NEW_DIR
```

`--root` names the server folder, as in the server package's QUICKSTART.md; from inside `NEW_DIR`, plain
`verity-server` does the same.

It prints its settings and its pub check. A mixed 0.0.28 and 0.3 server checks the pub files' parts at start-up and
names any file that is wrong instead of starting. See [docs/OPERATING.md](OPERATING.md), "Run", for the rest.

Then check, with a 0.0.28 client or the site:

1. Log in with an account from the source, using its old password.
2. Pick a character: its items, gold, level and position are as they were.
3. Talk to a quest NPC whose quest the report counts as `exact`, and play it a little.
4. Type `status` at the server's console.

If the login fails with "wrong password", check that `config/verity.ini` has `password_hash = argon2id`, and that
the account is not in the report as `password_reset_required`.

## Step 11. Put the world on the site

The site must carry the new world's pubs and maps. Without them, every new browser downloads them from the game
server. Build the site's assets with the world laid over your client's data, then check that the site matches the
server byte for byte:

```
TOOLS/verity-assets --from CLIENT_DIR --out ASSETS_DIR --overlay NEW_DIR/client-overlay \
    --site-server eo.example.org:443
TOOLS/verity-worldtool verify --server NEW_DIR --site ASSETS_DIR
```

`verify` ends with exit 0 when the site matches. Exit 1 lists each pub part or map that differs: build the assets
again from the same `NEW_DIR`. Run both again whenever the server's pubs or maps change.
[docs/OPERATING.md](OPERATING.md), "Run a private server for players", covers the site's host, port and TLS.

## Step 12. Tell your players

Pass this on as it is:

> Your account and characters have moved to the new server. Log in with your old password. From now on, passwords
> are not case-sensitive, and these characters in a password are ignored: `' % [ * ] ( , ) & { # } " : ; = / \`

Why: the original server checks passwords this way, and EO Verity keeps it. The old password is checked once, as the
old server stored it, and then stored again under the original's rule.

Also tell them, from the reports:

- **Quests left out.** Each quest the world report lists as `quest_not_carried` is not on the new server, and
  progress in it is gone (`quest_progress_dropped` in the database report). Their files are in
  `NEW_DIR/quests-source/` if you want to rewrite them by hand in the original's quest language.
- **Anything else the reports list that a player would notice**, such as a title cut short (`text_truncated`), or
  bank items that did not fit (`blob_overflow`). Each entry names the character.

## Adding a second server

`--merge` adds a second source server's accounts, characters, guilds and bans to the database the first import
made, so that the players of both play on the one new server. The world stays the first server's.

For the second server, do steps 1, 2 and 6 to 9, with `SOURCE_DIR` naming its folder. Leave out steps 3 to 5,
which made the world and the database.

In steps 6 and 7, add `--merge`. Whether to give `--world-map` depends on the second server's world:

- **The same world as the first** (shards of one server, or its test server: the same pub, quest and home files):
  give the first server's map, `--world-map import/world-map.json`, as step 7 does. Homes and quest progress then
  carry as they did for the first server.
- **Any other world:** leave `--world-map` out, as the commands below do. The second server's characters start at
  the default inn with no quest progress, and the report names each one. The first server's map would be wrong for
  them without any warning: a quest id that both worlds use for different quests would carry its progress into the
  first world's quest of that id.

To tell whether the two worlds are the same, run this in each source folder. The same checksum means the same
world:

```sh
cd SOURCE_DIR && find data/pub data/quests data/home.ini -type f | LC_ALL=C sort | xargs sha256sum | sha256sum
```

These are EOSERV's and etheos's default places. If `config.ini` names others (`EIF`, `ENF`, `ESF`, `ECF`,
`QuestDir`, `HomeFile`), use those. REOSERV keeps its inns in `data/pub`, so leave out `data/home.ini`. On macOS,
type `shasum -a 256` for `sha256sum`; on Windows, run it in Git Bash.

Give the reports their own names, so that the first import's stay:

```
SERVER/verity-dbtool import-eoserv --source eoserv --from sqlite:SOURCE_DIR/database.sdb --source-dir SOURCE_DIR \
    --to data/endless_db.sqlite --merge --dry-run --report json --report-file WORK_DIR/db-merge-dry-run.json
SERVER/verity-dbtool import-eoserv --source eoserv --from sqlite:SOURCE_DIR/database.sdb --source-dir SOURCE_DIR \
    --to data/endless_db.sqlite --merge --accept-loss --report json --report-file WORK_DIR/db-merge.json
```

Then step 8, right after the merge and before any ban or login. Give `verify-import` the merge's own flags and
`--merge` (and `--world-map` too, if the merge had it):

```
SERVER/verity-dbtool verify-import --source eoserv --from sqlite:SOURCE_DIR/database.sdb --source-dir SOURCE_DIR \
    --to data/endless_db.sqlite --merge
```

It compares only the rows the merge added, and counts the target's other rows on a `not compared` line. Exit 0:
they are as the merge maps the source. Exit 1: read the `differs` lines, as in step 8. Exit 4: the target holds no
finished merge of this source with these flags; give it exactly the merge's. Without `--merge`, `verify-import`
checks an import into an empty target, so on a merged target it lists the first server's rows as differences.

- **The first server's rows stay as they are.** The second's go in after them. Each ident moves past the target's
  highest, and each account keeps its characters and its password.
- **No name may be in both.** An account, a character, or a guild's tag or name that the target has already
  (compared ignoring case and trailing spaces, as the original compares them) is `duplicate_name`. `--check`,
  `--dry-run` and the import all stop on it with exit 4, before the backup, and write nothing; the report lists
  each one. Rename them in the second server's database (or in the target), then run again.
- `--merge` with `--replace` is exit 2: one keeps the target's rows, the other empties them.
- Running the same merge again finds it done, and exits 0.
- **MariaDB:** an interrupted merge (exit 6) resumes only with `--merge --resume`, from the staging file beside the
  backup. If that file is gone, `--resume` refuses and names the backup: restore the target from it, then merge
  again.

## Reading a report

`--report json` prints the report on standard output and the summary on standard error. `--report-file FILE` also
writes it to `FILE`, readable only by you: it names accounts and characters. It never holds a password, a hash, a
salt or an e-mail address. Keep report files outside `NEW_DIR`: the world tool refuses a `--to` folder that has
anything in it.

"Readable only by you": both tools make the file themselves, anew each time, so that only you can open it. On Linux
and macOS that is mode 0600; on Windows, an access list that allows only your user and ignores the folder's own. The
same goes for the world tool's `import/server.ini.proposed`, which holds the source's settings, and for the
password file `verity-dbtool setup` generates. To check a file on Windows, `icacls FILE` should list your user
alone; on Linux and macOS, `ls -l FILE` should show `-rw-------`.

The summary counts the issues by severity:

| severity | meaning |
|---|---|
| `error` | the run stops. Fix what it names |
| `loss` | something the original has no place for, or that the source lacks. The run stops with exit 3 unless you accept it (`--accept-loss`, `--accept-loss-file`) |
| `warning` | carried, but look at it (for example `name_too_long_for_client`, `over_slot_limit`, `password_reset_required`) |
| `info` | for the record (for example `defaulted`, `quest_approximate`, `vendor_id_assigned`, `ban_expired_skipped`) |

Each issue in the JSON has its `code`, its `severity`, what it is about (a file, a record, a name) and a `detail`
in plain words. The losses you are most likely to see:

| code | what it means | what you can do |
|---|---|---|
| `quest_not_carried` | a quest the new server does not run: it uses something the original's engine lacks (branches, cross-quest actions, stat checks, random rolls), it does not parse, or no quest NPC starts it; `detail` says which | rewrite it by hand from `quests-source/`, or accept the loss |
| `config_not_carried` | settings with no counterpart (rates, PK, weddings, admin levels per command, ...) | none: the original's behaviour is fixed |
| `drop_odds_changed` | drop chances that the original's single roll cannot give exactly | accept, or change the drops in the source and run again |
| `value_clamped` | a number larger than the original's field (a price, an amount); the entry gives both values | accept, or change the source and run again |
| `field_dropped` | a source record or list the import leaves out, such as a drop, shop or learn list that is not whole (the source server skips it too), or a map past the original's map ids | fix the source and run again, or accept it |
| `source_missing` | a file the source's own settings count but do not have, such as a map past the last one in its maps folder; that map is empty in the new world | add the file to the source and run again, or accept it |
| `arena_timing_changed`, `arena_entry_changed` | an arena that is carried into `pub/dta001.eaf`, but whose rounds run as the original's do: the "arena full" notice every second round, the original's rules for who is let in, and the time between rounds counted in the original server's seconds (1.5625 real seconds each at the default `tick_ms`: a source's 60 seconds become 38 of them, 59.38 seconds; the line shows the rounding) | accept: the original's arena rules are fixed |
| `arena_spawn_not_carried`, `arenas_not_carried` | an arena spawn tile off its map, or an arena on a map the new world does not have | fix the source's arenas and run again, or accept it |
| `ban_timed_not_carried`, `ban_hdid_not_carried` | bans the original cannot hold | step 9 |
| `character_orphaned` | a character whose account does not exist in the source | none: it has no account to log in to |
| `duplicate_name` (an error) | with `--merge`: a name the target has already | rename it in one of them ([Adding a second server](#adding-a-second-server)) |
| `text_truncated`, `blob_overflow` | text or lists longer than the original's columns | tell the player (step 12) |

Every code is in EOSERV_IMPORT.md, sections 8.5 and 13.

## If you are an agent

Follow AGENTS.md, and these rules on top:

- Do the steps in order. Never skip `--check` and `--dry-run` before a real run.
- Never pass `--accept-loss` or `--replace` before you have run the dry run and shown the operator its losses, in
  your reply, from the report. The report is the only place to read losses: do not infer them from the summary's
  counts or from the source files.
- Never write an `--accept-loss-file` yourself, and never add to one. If the operator gave you one, pass it with
  `--accept-loss-file`; it stops the run at any loss it does not list. If the operator's instructions name exactly
  which losses to accept, and every loss in the dry run's report is among them, you may pass `--accept-loss`, and
  say so in your reply.
- When a loss is not accepted, you cannot go on unattended. Stop after the dry run and report its losses, `verify`'s
  result, and how the operator can accept them (`--accept-loss-file`). That is the expected end of such a run, not a
  failure.
- The dry run's scratch copy goes beside its report file (`--work-dir` to choose): keep both in `WORK_DIR`, inside
  the folders you were given.
- With a `verity-dbtool` that has no `import-eoserv`, only the world can move (see "Moving only the world" above):
  do the world steps, say that accounts and characters are not moved, and why.
- Never ban an account (step 9) on your own. List the `ban_hdid_not_carried` and `ban_timed_not_carried` entries
  for the operator.
- Never print a password, a salt or a secret file's contents. Give database passwords through the environment
  variables or `_FILE` variables above, never on a command line.
- Never print the source's settings files (`config.ini` and the files it names, `speech.ini`, `Config.toml`) with
  `cat`, `type`, `Get-Content`, an editor or a search that shows whole lines: EOSERV's hold `PasswordSalt`. To see
  what the source's settings give, run step 3's `--check` and read its report, which never holds the salt. If you
  need one setting the report lacks, print only that key's line, naming the key exactly, for example
  `grep -i '^MaxPlayers[[:space:]]*=' SOURCE_DIR/config.ini`. Never search for a pattern that could match
  `PasswordSalt`, such as `-i salt`, `pass` or `.*`.
- Use only the folders the operator named. If one is missing, say which and stop: never search the machine for it,
  download it, or make a stand-in for it.
- Never write into `SOURCE_DIR` or `BASE_DIR`, and never run either tool against a server that is running.
- Report the `exit N` line of every `verity-worldtool`, `verity-assets` and `verity-dbtool` command you ran, and
  the report files you wrote.
