# Configuring the server

The ported 0.0.28 server reads two kinds of settings:

- **The original's files, unchanged.** `config/server.ini` and the data files (maps, pub, quests, news) are read by the
  original code exactly as before. That includes server.ini's TCP port and its MySQL keys. The MySQL keys are read but
  unused, as they were in the original.
- **`config/verity.ini`, new.** These are the settings the port adds:
  - which listeners run (TCP and WebSocket, with or without TLS);
  - which database backend is used;
  - how passwords are stored;
  - the licence switch and the timer period;
  - the refresh after a refused step.

  The fully commented example is [`server/config/verity.example.ini`](../../server/config/verity.example.ini). Copy it
  to `config/verity.ini` in the server folder. A test checks that the example lists every key with its real default.

```
verity-server [--root DIR] [--config FILE] [--forbid-port N]...
```

- `--root`: the server folder, holding config/, maps/, pub/ and so on. The default is the current folder.
- `--config`: another settings file. A file named here must exist. Without `--config`, a missing `config/verity.ini`
  simply means every setting takes its default.
- `--forbid-port`: adds to `[network] forbid_ports`.

## Security

Read this before a server is opened to the public.

- **The original's password storage is readable.** `[security] password_hash = legacy` keeps 0.0.28's
  `ENCODE(password, 'eoeokeyendl')`: reversible obfuscation with a key in the code, not hashing. Anyone who gets the
  database, or a backup of it, reads every password.
- **Use argon2id.** The example config sets `password_hash = argon2id`, so a new install hashes from the start: a
  database made by `verity-dbtool init` already has the `password_hash` column it needs. An existing database (or a
  MySQL one made from `schema.mysql.sql`) needs `verity-dbtool upgrade-schema` once; the steps are under
  [security] below. Legacy accounts keep logging in and are hashed at their next good login (`upgrade_on_login`, on by
  default), or all at once with `verity-dbtool migrate-passwords`.
- **A config without the key stays legacy.** The built-in default is `legacy`, so a 1.0.0 `verity.ini`, which has no
  `password_hash` line, behaves exactly as before.
- **Passwords are case-insensitive.** The original lower-cases every password and drops some symbols before it
  stores or compares it (`Db_SanitizeString`, at create, login and change), and both schemes keep that, so existing
  accounts still log in and 0.0.28's rules hold: `Secret12` and `secret12` are the same password, and so are `pass'1`
  and `pass1`. Tell your players.
- **The connection is not encrypted.** The client sends the password inside the EO packet encoding, which is not
  encryption; hashing protects the database, not the wire. Have the browser client connect with `wss://`.

## Every key

The value in brackets is the default.

### [server]

| key | default | meaning |
|---|---|---|
| `activity_log` | `off` | `on` prints a console line for each connection and session event, `[verity-server] HH:MM:SS <event> #<id> ...` (the host's local time, 24-hour; only these lines carry it): connect and disconnect (tcp or ws, the address, and `closed by the client`, `closed by the client (connection reset)`, `connection lost (socket error N)` or `closed by the server`, which names the packet the server dropped the connection for: `closed by the server (CHARACTER NEW)`), login ok and refused (with the reply code), account created, character created (its name as stored), create refused (`code=1 (exists)`, `code=2 (full)`, `code=3 (full)` or `code=4 (not approved)`, and the name asked for) and deleted, enter game, logout, resume ok and refused. A drop whose resume token is held ends `held for resume` and is no logout: the resume brings the player back (one `resume ok` line; its login and entry print none), or the window's end is the logout (`, resume window expired`). So does an accepted resume whose connection ends before it enters the game (the token keeps its window), and after a restart the new process prints the window's end of each token the last one left held (`logout account=... character=..., resume window expired`). Each line names the connection (`#12`) and, once the session has them, the account and the character. Never a password, a hash, a token, chat or a packet's contents (ADAPTATIONS.md A-ACTIVITY). `off`, the default, prints none of them. |
| `licence` | `off` | `on` turns on the original licence check: the listener opens only with a valid serial for the machine (SEMANTICS.md S-LICENCE). |
| `log_level` | `info` | `debug` also logs, for each connection through a trusted proxy, the client address it was given. |
| `refused_step_refresh` | `on` | A step the server refuses because an npc stands on the tile gets a refresh (`OP_REFRESH AC_RESULT`, the reply F12 gets), so the client is put back where the server has the player. The client walks onto tiles it saw free, and an npc that moved there first is the usual way a client ends up a tile off; the original refused such a step without a word, and the player stayed off until F12 or until more than 3 tiles apart. `off` keeps the original's silence, byte for byte (ADAPTATIONS.md A-STEPSYNC). |
| `tick_ms` | `15.625` | The game timer's period, from 1 to 1000 ms; fractions are allowed. `15.625` (64 Hz) is the speed the original actually ran at: its 10 ms timer ticked every 15.625 ms on a standard Windows host. `10` is the rate the code requests, about 1.56x faster than the original ran: NPCs, regeneration, the login guard and every other timer. The original's "seconds" are 100 periods each (1.5625 real s at `15.625`), so the arenas' `spawn_time` (`pub/dta001.eaf`, ADAPTATIONS.md A-ARENAS) counts those: the original's 60 between rounds are roughly 94 real s; `verity-worldtool import` converts an EOSERV or REOSERV arena's real seconds at the base folder's `tick_ms`. The value gives the same speed on Windows, Linux and Docker (SEMANTICS.md S-TIMER). Now() reads the clock in whole steps of the same period, as GetLocalTime did on the host the original ran on (SEMANTICS.md S-NOW). |
| `view_edge_updates` | `off` | Ghosts at the edge of the view. The original sends a step only to the players in view of the tile it ends on, a warp or a logout only to those in view of the tile left, and an npc's kill only to those in view of the attacker (a swing) or, for a spell, to those within 12 steps of the npc measured from its tile. A client keeps a player or an npc it is not told about on the last tile it was told of, and drops it only once that tile has been out of its own view for a short grace (a few of its cleanup passes); one back in view before then stays where it was. So one is left drawn, standing, until F12: when it steps out of the 0.3.29K client's view (which is the server's own, 12 steps, and toward the lower right 15 for an npc, 14 for a player); for both clients, when their player steps away and back within the grace while it moves, warps or logs out, or when their player's step is still on its way to the server; and when a kill is not sent (the 0.0.28 client: only a spell's kill of an npc 13 or 14 steps to its lower right). `on` keeps, for each player, what its client holds, by the client's own rules, from the packets it is sent: a step, an npc's move or a kill also goes to each player whose client holds that one in its view, and after each of a player's own steps whatever its client holds in its view that is not there on the server is put right (a step, a removal and an add where it is, an npc's move, a kill). A step goes to the players within both clients' player view of the walker (14 steps toward their lower right, where the original's 15 made the client ask for the walker again at each step), and an item's removal to each player within 12 steps of it: a pickup's, and the removal of the old items a new quarter of ground-item indexes clears, before the new item that takes the index, which the original never sent. Clients are sent only what they hold, or the truth. `off` sends the original's packets to the original's recipients, byte for byte; with `on` a 0.0.28 client still gets the original's steps, byte for byte, while the walker is within 14 steps toward its lower right and 12 any other way. On in `presets/0.3.29k-extended` (ADAPTATIONS.md A-VIEWEDGE). |

### [network]

| key | default | meaning |
|---|---|---|
| `tcp_enabled` | `on` | The original TCP listener, which the 0.0.28 client connects to. |
| `tcp_bind` | `0.0.0.0` | The IP address to listen on:<br>`0.0.0.0` means every IPv4 interface, as in the original;<br>`127.0.0.1` means this machine only;<br>`::` means every IPv6 interface (and IPv4 on most systems). |
| `tcp_port` | `server.ini` | The TCP port. `server.ini` means server.ini's port, as in the original; a number overrides it. |
| `ws_enabled` | `on` | The WebSocket listener, which the browser client connects to. Each binary message carries exactly the bytes of one original packet send. |
| `ws_bind` | `0.0.0.0` | As `tcp_bind`. |
| `ws_port` | `8079` | The WebSocket port. |
| `ws_path` | `/` | The URL path the WebSocket answers on. Any other path gets 404. It must start with `/`. |
| `wss_enabled` | `off` | TLS on the WebSocket listener (`wss://`). |
| `cert_file` | (none) | For `wss`: the PEM certificate chain. |
| `key_file` | (none) | For `wss`: the PEM private key. |
| `forbid_ports` | (none) | Ports the server must never listen on, comma separated. |
| `trusted_proxies` | (none) | Proxies whose word on the client's address is taken: addresses or CIDR ranges, comma separated. See "Behind a proxy". |
| `tcp_proxy_protocol` | `off` | `v1` or `v2`: a trusted peer on the TCP listener sends a PROXY protocol header first. |
| `ws_proxy_protocol` | `off` | The same for the WebSocket listener (before TLS and HTTP). |
| `resume` | `on` | Seamless reconnect for WebSocket clients: see "Seamless reconnect" below. `off` also deletes every stored token at start-up. TCP clients always keep the original behaviour. |
| `resume_window_s` | `30` | How long after a connection ends, or the server stops, its token can still resume it: 1 to 3600 seconds. |

**Seamless reconnect** (ADAPTATIONS.md A-RESUME; the wire format is in [PROTOCOL-EXT.md](PROTOCOL-EXT.md)). After a
short restart or a dropped connection, the browser client reconnects and continues in game instead of showing the
lost-connection box. It resumes only when nothing it has loaded could be stale:
- the item, npc, spell and class files must have the same ids and record counts as the server's;
- the character's saved map must be the map the client has loaded, with the same checksum and size;
- the server's compatibility id must be the one the client was given.

When anything differs (`content_changed`), the client falls back to the original: the lost-connection box, then a
normal login, where the original file-update flow fetches the new pubs and maps. Nothing is reloaded mid-game. So
after an update that changes pub files or maps, players log in again as before; a restart that changes neither
(code, settings) is seamless.

A resumed connection runs the original login with every original check: bans, the access lock, the login queue,
an account already online, the player limit. The server keeps only each token's SHA-256 (SCHEMA.md). A token ends on
logout, on a password change on the account, and when its window passes.

For a planned restart, use the console `restart` or stop the service (SIGTERM). Both run the original shutdown, which
saves every player, and tell WebSocket clients to resume (close code 4001). `restart` exits with code 75 for the
service manager to start the server again: systemd with `Restart=on-failure`, or Docker with
`restart: unless-stopped`. The console `shutdown` tells clients the server is not coming back (close code 1001).

**When to use wss.** A page served over `https://` may only open `wss://` connections. Turn wss on when the browser
client is served over https and connects to this server directly.

If a reverse proxy (nginx, Caddy, a cloud load balancer) ends TLS for you, leave wss off. Point the proxy at `ws_port`
and set `ws_path` to the path the proxy forwards.

**Behind a proxy.** The original keys several rules on the connection's address:

- `Logins::HandleAddress`: an address other than 127.0.0.1 may connect only once every 12 seconds;
- bans by address;
- the `ipaddress` stored with a new account, and the logs.

Behind a reverse proxy, a load balancer or Docker Desktop's port forwarding, every player arrives from the proxy's
address: they would all share one 12-second slot and one ban. `trusted_proxies` lists the proxies whose word is
taken. The game code is unchanged: it reads the result as the socket's `RemoteAddress`, as before.

- **Only for a listed peer.** A connection whose peer is not in the list is taken at its own address, whatever
  headers or bytes it sends. So a player cannot choose their address.
- **WebSocket headers.** The upgrade request's `Forwarded` (RFC 7239, `for=`) or, without it, `X-Forwarded-For`
  headers are read from the right. Each listed proxy vouches for the hop before it, and the first hop that is not
  a listed proxy is the client. A client's own `X-Forwarded-For`, passed along by the proxy, sits to the left of
  that and is never reached. A hop that is not an address (`unknown`) stops the walk at the last listed proxy.
- **PROXY protocol.** With `tcp_proxy_protocol` or `ws_proxy_protocol` set to `v1` or `v2`, a listed peer must
  send a PROXY header (HAProxy's spec) before anything else. A connection without a valid one is closed. `LOCAL`
  (health checks) and `UNKNOWN` keep the proxy's own address. This is how a TCP proxy (HAProxy, nginx `stream`, a
  network load balancer) passes the address of a 0.0.28 client, which has no headers.
- **Checking it.** `log_level = debug` logs each address taken from a proxy, e.g.
  `debug: ws client 203.0.113.5 (via proxy 127.0.0.1)`.

nginx in front of the WebSocket listener, ending TLS (the browser client connects to `wss://eo.example.com/ws`):

```
location /ws {
    proxy_pass http://127.0.0.1:8079;
    proxy_http_version 1.1;
    proxy_set_header Upgrade $http_upgrade;
    proxy_set_header Connection "upgrade";
    proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
    proxy_read_timeout 1h;
}
```

```
[network]
ws_bind = 127.0.0.1
ws_path = /ws
trusted_proxies = 127.0.0.1
```

Caddy does the same with `reverse_proxy /ws 127.0.0.1:8079`: it sets `X-Forwarded-For` itself, and the same
settings apply.

nginx `stream` in front of the TCP listener, passing the 0.0.28 client's address:

```
stream {
    server {
        listen 8078;
        proxy_pass 127.0.0.1:18078;
        proxy_protocol on;
    }
}
```

```
[network]
tcp_bind = 127.0.0.1
tcp_port = 18078
trusted_proxies = 127.0.0.1
tcp_proxy_protocol = v1
```

When the proxy runs on another machine or in another container, list its address (or its network, such as
`172.16.0.0/12` for Docker's default networks) instead of 127.0.0.1. Never list a range your players connect
from.

### [database]

| key | default | meaning |
|---|---|---|
| `backend` | `sqlite` | `sqlite` or `mysql`. `mariadb` is accepted as another name for `mysql`. |
| `sqlite_path` | `./data/endless_db.sqlite` | The SQLite file. Create it with `verity-dbtool init <file>`. It holds the accounts and their password values, so `init`, `import` and `setup --sqlite` create it owner-only: mode 0600 on Linux and macOS, and on Windows a file only the user who made it can open. Run the server as that user. A server that runs as another user needs that user to have access: on Linux `sudo chown verity: data/endless_db.sqlite` (with `verity` as the server's user; it also needs write access to `data/` for SQLite's journal), on Windows `icacls data\endless_db.sqlite /grant "<user>:(M)"`. |
| `mysql_host` | `127.0.0.1` | The MariaDB/MySQL server. |
| `mysql_port` | `3306` | |
| `mysql_database` | `endless_db` | Create its tables with `server/sql/schema.mysql.sql`. |
| `mysql_user` | (none) | |
| `mysql_password` | (none) | Prefer the `VERITY_DB_PASSWORD` environment variable. |

**Which backend.**

- **SQLite** needs nothing installed. It reproduces the MySQL 4/5 storage rules the original relied on (SCHEMA.md).
- **MySQL** runs the original's SQL on the kind of server it was written for:
  - Use MariaDB, or MySQL 5.x.
  - MySQL 8 removed `ENCODE()`/`DECODE()`, which the account code uses.
  - The server sets the session to the non-strict `sql_mode` of the original's MySQL servers, so values are cut and
    clamped, not refused.
  - The connection uses latin1, so the game's bytes are stored unchanged.
- **Moving data.**
  - `verity-dbtool import <dump.sql> <db.sqlite>` loads a mysqldump into SQLite, or an export of ours. The new database gets the
    `password_hash` column when the dump has it, so a backup made under argon2id restores; a 1.0.0 dump, which has none,
    imports as before.
  - `verity-dbtool export <db.sqlite> <out.sql>` writes one out. It leaves out `endl_resume_tokens`, the server's
    resume tokens: they are session state that lives `resume_window_s` seconds, not data worth a backup, and a
    restored server starts without them (a player who dropped just before the backup logs in again).
  - A dump that does have token rows (an export by 1.0.0 or 1.0.1, or a mysqldump) still imports: the table is made
    with the server's own schema and the rows go in. The server deletes the expired ones when it starts.
  - `verity-dbtool upgrade-schema`, `migrate-passwords` and `restore-accounts`: see [security] below.
  - From EOSERV, etheos or REOSERV: `verity-dbtool setup`, `import-eoserv` and then `verify-import`, in the order
    [MIGRATING_FROM_EOSERV.md](../MIGRATING_FROM_EOSERV.md) gives ([EOSERV_IMPORT.md](EOSERV_IMPORT.md), section 8).
    `verify-import` takes the import's own source, salt, world map and target. It maps the source again, compares
    it with the target field by field, and writes nothing. It exits 0 when the target matches, and 1 for a
    difference, each named on a `differs` line. For wrong arguments, a target or a source it cannot use, it gives
    `import-eoserv`'s own codes (2, 4, 5). It replaces the `--dry-run --compare` of the import's first design.
  - `verity-dbtool setup --sqlite <db.sqlite>` makes a new database for an import from EOSERV, etheos or REOSERV: the
    original's tables, the `password_hash` column and the import tables (SCHEMA.md). With `--check` it only
    reports what is there.
  - `verity-dbtool setup --mysql --user <name> [--host 127.0.0.1] [--port 3306] [--database endless_db]
    [--user-host %] [--admin-user root] [--new-password-file <file>] [--check] [--write-config <verity.ini>]` makes
    a MariaDB database for the server and for an import, as the admin user, whose password it reads from
    `VERITY_SETUP_ADMIN_PASSWORD` or the file `VERITY_SETUP_ADMIN_PASSWORD_FILE` names (never an argument).
    - It first calls `DECODE()`, which the login query needs: a server without it (MySQL 8 and later) is refused
      with exit code 4, whatever its version string says.
    - It creates the database in latin1 (`latin1_swedish_ci`, the original's), every table the server and the import
      use (the original's seven, `password_hash`, `endl_resume_tokens` and the two import tables), and a user that
      may only SELECT, INSERT, UPDATE and DELETE in it. The server then needs no other right: it creates nothing
      that is there.
    - The user's password comes from `VERITY_DB_PASSWORD` or `VERITY_DB_PASSWORD_FILE`, as the server's does. With
      neither, setup generates one and writes it to `--new-password-file`, a new file only the current user can read
      (mode 0600; on Windows an access list that allows that user alone, with nothing inherited).
    - A user that is there keeps its password, and gets the four rights. Setup warns when it holds more, and when
      the password given does not log in as it (the server would be refused). Running setup again changes nothing.
      `--check` reports what is missing and changes nothing (exit 4 when anything is).
    - `--write-config` adds the `[database]` keys (never the password) and `[security] password_hash = argon2id` to
      the settings file, only those that are missing; a key with another value is left as it is, with a warning.
    - Names that go into SQL (`--database`, `--user`, `--admin-user`) must be 1 to 32 of A-Z, a-z, 0-9 and `_`.
  - `verity-dbtool import-eoserv --from sqlite:<database.sdb> --to <db.sqlite> [--source-dir <folder>]
    [--world-map <world-map.json>]` (or `--from dump:<file.sql>`) fills that database from an EOSERV, etheos or
    REOSERV one. `--source-dir` is an EOSERV or etheos server's folder, read for `PasswordSalt` and `SeoseCompat` (or
    give the salt with `--salt-file`); a REOSERV source needs neither, since REOSERV hashes with no salt. A REOSERV
    database must be one its own migrations have brought up to date (start REOSERV once); its ids are kept, its text
    is encoded to Windows-1252, and its quest progress is carried through `--world-map`'s `source_states`. `--check`
    reports and `--dry-run` converts into a scratch copy; neither writes the target. Every run that would lose data
    stops with exit code 3 unless given `--accept-loss`, or `--accept-loss-file
    <file.json>` listing the losses accepted (docs/server/accept-loss.schema.json; the run goes on only when the list
    covers every loss, and otherwise names what it leaves out); `--report json` prints the
    report (docs/server/import-report.schema.json) and `--report-file` saves it, readable by the current user alone
    (it names accounts; 0600, on Windows an owner-only access list). The import takes a backup first
    (`--backup`, else `backups/import-<time>.sqlite`) and writes in one transaction. **Stop the server first:** the
    original keeps no lock, so the import warns when the server's `logs/` changed in the last ten minutes, and
    `--replace` refuses while a character is online.
  - Into MariaDB, `import-eoserv --config config/verity.ini` (with `[database] backend = mysql`, the database made by
    `setup --mysql`, the user's password from `VERITY_DB_PASSWORD` or `VERITY_DB_PASSWORD_FILE`) refuses a server
    without `DECODE()` (exit 4), as setup does. The original's tables are MyISAM, without transactions, so the
    import goes in two steps (EOSERV_IMPORT.md 8.4):
    - the backup, `--backup` or else `backups/import-<time>.sql`: every `endl_` table as INSERT statements, which
      `verity-dbtool import` reads;
    - the converted rows into a SQLite staging file beside the backup (`import-<fingerprint>.staging.sqlite`), then
      into the target in batches of 500 by key, each finished batch recorded in `endl_import_runs`. The staging file
      is deleted when the load is done.
    - A load that stopped (a crash, a lost connection) leaves its run in `endl_import_runs`. The next run stops with
      exit code 6 until it is given `--resume`, which finishes the same import from its last finished batch, or
      `--replace`, which backs up and starts again (and drops the interrupted run's record, even from a target with
      no rows). `--resume` of another source or other options is exit 4. A `--resume` takes no new backup: the
      interrupted run's holds the target as it was before the import. Give the same `--backup` (the file or its
      folder), so the staging file is found and its rows are loaded as they are; without it, the rows are converted
      again.
  - `verity-dbtool set-password <db.sqlite> <account>` (MySQL: `--config config/verity.ini <account>`) sets an
    account's password under argon2id. It reads the password from stdin's first line, or from the file named by
    `VERITY_SET_PASSWORD_FILE`, never from an argument, which other users of the host could read.
  - `verity-dbtool ban-account <db.sqlite> <account>` (MySQL: `--config config/verity.ini <account>`) bans an
    account as the original's permanent ban does (`endl_accounts.banned = 1`: the login refuses it), and
    `unban-account` lifts it. An unknown account is an error that names it. Stop the server first: both refuse
    while a character is online, as the import does.
  - An etheos database on SQL Server is read from a folder of CSV files (`--from csv:DIR`), for both
    `import-eoserv` and `verify-import`, exported with PowerShell 7 as the guide's step 2 shows. A file that cannot
    be read is exit 5, naming the file and line.
  - `import-eoserv --boards-to FILE` carries a REOSERV source's message boards into the original's
    `pub/dbb001.ebf`: boards 1 to 8, each board's newest 28 posts. The admin board's posts are not carried, for
    privacy. Posts that are not carried are `board_post_dropped` losses. The file is never written over existing
    posts, into a missing folder or into a running server's folder (exit 4).
  - `import-eoserv --merge` adds a second server to a database that has rows. It loads the source after the
    target's rows, with every ident moved past the target's highest. A name the target has already (an account, a
    character, a guild's tag or name, ignoring case and trailing spaces) is `duplicate_name`: exit 4, before the
    backup, with nothing written. It cannot be combined with `--replace` (exit 2). On MariaDB an interrupted merge
    resumes only with `--merge --resume`, from the staging file beside the backup; without that file, restore the
    target from the backup and merge again. `verify-import --merge`, with the merge's own flags, then checks only
    the rows that merge added: exit 0 when they match, 1 for a difference, 4 when the target holds no finished
    merge of that source with those options. Plain `verify-import` is for an import into an empty target. The
    guide's "Adding a second server" has the steps.
  - Every `verity-dbtool` command ends with the line `exit N` (`--version` prints only the version). A missing input
    is named on standard error and nothing is made:
    - exit 5 when a file the command reads is missing: `import`'s dump, `export`'s and `verify`'s database,
      `verify`'s dump, or `restore-accounts`' backup file;
    - exit 4 when the database a command changes is missing: `upgrade-schema`, `migrate-passwords`,
      `restore-accounts`, `set-password`, `ban-account` or `unban-account`. Make the database with `verity-dbtool init`
      or `setup` first.

### [security]

| key | default | meaning |
|---|---|---|
| `password_hash` | `legacy` | `legacy`: the original's storage, unchanged. `argon2id`: Argon2id hashes (libsodium). The default applies when the key is missing (every 1.0.0 config); the example config sets `argon2id` (Security, above). |
| `memory_kib` | `19456` | argon2id: memory per hash, in KiB (8192 to 1048576). |
| `iterations` | `2` | argon2id: passes over that memory (1 to 32). |
| `parallelism` | `1` | argon2id: lanes. Must be 1: libsodium's Argon2id uses one lane. |
| `upgrade_on_login` | `on` | argon2id: an account that still has a legacy value is rehashed after its next good login (and a hash made with other parameters is remade). |

**Use argon2id on a public server.** The original stores `ENCODE(password, 'eoeokeyendl')`. ENCODE is reversible
obfuscation, not hashing: anyone who gets a copy of the database, or a backup of it, reads every password. With
argon2id the server keeps only a salted Argon2id hash and checks it in constant time. The defaults are OWASP's
minimum (19 MiB, 2 passes, 1 lane). Each check or hash takes about 20 ms of CPU at the defaults; it runs on the
database thread, beside the game (ADAPTATIONS.md A-PWTHREAD), so a login never holds up the other players, but larger
`memory_kib` or `iterations` slow every login and every query queued behind it, and more than 20 queued queries
answer each login Busy.

**What hashing does not change: the wire.** The 0.0.28 protocol sends the password to the server as the original
did, inside the EO packet encoding, which is not encryption. Hashing protects the database, not the connection. On a
public server, have the browser client connect with wss:// (`wss_enabled`, or a proxy that ends TLS).

**Turning it on for an existing database.**

1. Stop the server.
2. `verity-dbtool upgrade-schema data/endless_db.sqlite` (MySQL: `verity-dbtool upgrade-schema --config config/verity.ini`)
   adds the `password_hash` column (SCHEMA.md). The server refuses to start under argon2id without it. A database
   made by `verity-dbtool init` has it already.
3. Set `password_hash = argon2id` and start the server. From then on:
   - new accounts and changed passwords are hashed;
   - accounts with a legacy value still log in, and are hashed at that login when `upgrade_on_login = on`.
4. Optional: `verity-dbtool migrate-passwords data/endless_db.sqlite --backup accounts.sql` hashes every remaining
   legacy value at once, after writing a backup (the file must not exist yet). It prints counts only.

The password that is hashed is the one the original compared: `Db_SanitizeString` lower-cases it and drops
`' % [ * ] ( , ) & { # } " : ; = / \` and the bytes 0xC8 and 0xFF, at create, login and change alike. Passwords therefore
stay case-insensitive under argon2id, exactly as in 0.0.28.

**Imported accounts.** An account from `verity-dbtool import-eoserv` has no password of the original's and no
hash yet; its EOSERV value waits in `endl_import_passwords` (SCHEMA.md). Under argon2id the server reads that table
at start-up and checks the account's first login against it, with the password as the player typed it (EOSERV's
passwords are case-sensitive and keep every character). That login stores the hash of the sanitised form above,
and from then on the account logs in like any other. Under legacy the carried passwords are not used: run imported
databases under argon2id.

Hashing runs on the game loop, like every other part of a login. One hash at the defaults takes tens of milliseconds;
raise `memory_kib` and `iterations` only as far as your logins per second allow.

Switching back to `legacy` is possible, but accounts created or hashed under argon2id have no legacy value and
cannot log in until they are restored from a backup.

Passwords and hashes are never logged; the start-up log names the scheme and its parameters only.

### [game]

| key | default | meaning |
|---|---|---|
| `clients` | `0.0.28` | The clients this server serves: `0.0.28`, `0.3.29` (the 0.3.29K client), or both, `0.0.28, 0.3.29`. Each connection's version is read from its init packet, and a 0.3 connection gets the 0.3 behaviour, so a mixed server serves both clients at once. A 0.3 client on a server without `0.3.29` among them gets the 0.3 client's "Incompatible server protocol" (raw init reply 20); one older than 0.3.29 on a server with it is told to get 0.3.29 (the client's own wrong-version message). Every other client on a server that serves 0.0.28 goes through the original's version check exactly as in 1.0.0. On a 0.3-only server a 0.0 client is told to get 0.3.29, and any other client gets reply 20. The default is 1.0.0's behaviour except for the 0.3 client's refusal: a 1.0.0 server let a 0.3.29 client in and spoke 0.0.28 to it. A mixed server checks its pub files at start-up, since one world folder serves both clients (ADAPTATIONS.md A-VERSIONS). The `presets/` folder's `verity.ini.fragment` files set this key for each client. |
| `ignore_warp_levels` | `off` | `on` lifts the level requirement of every warp on every map, without editing a map: a player of any level walks through a warp the map gives a level, on both clients. The server clears the level byte of each warp as it reads each map file, so its own checks pass (Walk_Execute, Player_CheckIdleWarp), and gives a map whose warps changed a changed id (the checksum in its header; the size stays). The id is what the server sends at login and with each warp to another map, so every client, the stock 0.0.28 and 0.3.29K clients and the web page alike, finds its copy of the map out of date, downloads the changed one through the original's own map download, once, and its own level check ("You are not ready", from the map file) passes too. No packet is new and the files in `maps/` are never written. A map with no levelled warp is served byte for byte. A change takes effect at the next start; setting it back to `off` gives the original ids again, so clients download the original maps once more. Admin and quest warps never checked a level and are unchanged. `off`, the default, keeps each warp's level, as the original (ADAPTATIONS.md A-WARPLEVELS). The start-up log says `warp levels: ignored` when it is on. |
| `count_levelup_kills` | `off` | `on` counts the kill that levels a player up toward a quest's kill step (`KilledNpcs`), as every other kill counts, for a swing and a spell alike. The original sends that kill's level-up reply (NPC CONFIRM) and stops there, before the quest's triggers, so the kill that levels a player up never counts: a player one kill from both a level and a quest step needs one kill more. With `on` the triggers run right after that reply, as after any other kill's; the packets and their order are otherwise the same. `off`, the default, keeps the original's (ADAPTATIONS.md A-LEVELUPKILL). On in `presets/0.3.29k-extended`. The start-up log says `level-up kills: counted` when it is on. |
| `restore_hp_on_respawn` | `off` | `on` gives a player who dies their max hp at the respawn, as an inn's sleep does, and tells their client at once with the minute recovery's own hp and tp packet (GAMEBAR SET; and the party's hp bar). The original respawns them with 0 hp: that 0 is saved, read back at the next login as it is, and lasts until the minute's recovery adds a tenth of the max hp. Max hp is the value chosen because the inn's sleep, the original's one restore of hp, gives max hp; nothing else changes (tp stays). `off`, the default, keeps the original's (ADAPTATIONS.md A-RESPAWNHP). Off in every preset. The start-up log says `respawn hp: restored` when it is on. |
| `drop_stale_trades` | `off` | `on` keeps a player connected when a trade add, remove or agree (TRADE ADD, REMOVE, AGREE) arrives after the trade is over: the partner closed it, left the game or is on another map. The original's handlers return false there and the server closes the connection, so an agree clicked as the partner closes the window, which crosses the close on the wire, drops the player. With `on` the packet is dropped and the trade closed as a close does: the player's offer cleared, its accept taken back, and TRADE CLOSE with its own id sent, which closes its trade window; a partner still paired with it on another map has its side closed too. A short packet still closes the connection. `off`, the default, keeps the original's (ADAPTATIONS.md A-TRADESTALE). On in presets/0.3.29k-extended, off in the others. The start-up log says `stale trades: dropped` when it is on. |
| `action_timer_counts_date` | `off` | `on` counts the date in the time since a player's last step, swing, spell, turn or sit, which the server compares with its 350 ms between actions (300 ms for a queued one). The original counts the time of day alone: an action on a later day at an earlier time of day than the last reads as sooner than it, so every action waits in the player's queue (the client shows the steps; the server puts the player back) until the clock passes the last action's time of day, and then the queued ones run at once. A player idle since the day before, or acting just after midnight after an action just before it, hits it. With `on` a gap the server cannot read (the clock set back) also counts as long enough. On one day the spacing is the original's to the millisecond. `off`, the default, keeps the original's (ADAPTATIONS.md A-ACTIONDATE). On in `presets/0.3.29k-extended`. The start-up log says `action timer: counts the date` when it is on. |
| `guild_create_all_members` | `off` | `on` makes every player who agreed to a new guild (GUILD ACCEPT, up to the ten the founder needs) a member when the founder makes it, as long as they are still in the game and not in a guild by then. The original makes the founder the leader and takes in only one of them, the first in the server's list of connections, and the others stay without a guild: they have to be recruited one by one, at 1000 gold from the guild's bank each. The cost and every other rule stay the original's: the founder's 50,000 gold, the bank's 10,000 start, the tag's checks, the five-second guard on requests, the ten who must agree. `off`, the default, keeps the original's (ADAPTATIONS.md A-GUILDCREATE). On in `presets/0.3.29k-extended`. The start-up log says `guild creation: every agreeing player joins` when it is on. |
| `npc_talk_scale` | `100` | Every npc's ambient talk rate (pub/ttd001.etf) times this, in percent, 0 to 1000, rounded down and capped at 100%: `25` makes a crow's 100% a 25% and a shopkeeper's 40% a 10%; `0` silences the ambient lines. The original rolls them on every 24th npc step (480 ticks: 7.5 s at the default `tick_ms`) for one npc in five of the npcs on the maps with players, each passing by its rate, and sends a line to the players in view of the npc; on a map of many high-rate npcs that is about a line a second (the 0.0.28 world's map 5: 33 crows at 100% among 50 npcs, about 53 "Krr!" a minute). `100`, the default, is the original's, and the roll is drawn at any value, so the random numbers run as the original's (ADAPTATIONS.md A-NPCTALK). |
| `npc_talk_map_gap_ms` | `0` | The least time, in ms (0 to 3600000), between two ambient npc lines on one map: a line rolled sooner after the last one said there is dropped. `0`, the default, is no gap, the original's. Talk is rolled every 7.5 s, so `45000` allows at most one line every 45 s on a map. |
| `npc_talk_same_npc_gap_ms` | `0` | The same, for npcs of one kind (ENF id) on one map, so a flock of crows does not say its line one after the other; other npcs on the map talk between. `0`, the default, is no gap. A line needs both gaps passed; a dropped line does not restart either. |
| `npc_talk_rate_override` | empty | Talk rates for single npcs, by ENF id: `id:rate, ...` (`1:2, 145:20`), each rate a percent from 0 to 100, in place of the data's rate and the scale. Empty, the default: none. A start-up with any of the four keys off its default logs `npc talk: scale ..%, map gap .. ms, same npc gap .. ms, .. rate overrides (..)`. |

### [v03]

These keys apply to 0.3.29K connections only (ADAPTATIONS.md A-V03-PAIRS); a 0.0.28 connection never reads them.

| key | default | meaning |
|---|---|---|
| `account_reply_timeout_s` | `10` | The seconds, 10 to 600, that the 0.3.29K client shows its "account accepted" progress after an accepted account name before it sends the new account. The server sends this time in ACCOUNT CONFIG before the name check's reply; without it the client waits its own 120 s [code: K `Animationprotector.cpp` SetServerReplyTimeout, which also clamps the value to 10-600]. The default, 10, is our choice [inferred]: no record of the official 0.3 server's value has been found, and the client's shortest wait is the closest it allows to 0.0.28's own wait (512 ticks); it also clears the original's create cooldown (a create within about 3 s of the name check is dropped). |
| `skins` | `4` | The skins, 1 to 12, a 0.3.29K player may choose at character create: skins 0 to `skins` - 1. The server sends it in LOGIN CONFIG, the client locks the others [code: K `Gfx_menu.cpp`, `Sys_mouse.cpp`, 12 slots, "Skin Lock"], and a create with another skin drops the connection, as the original drops one outside its own range. The default is the original's (0 to 3). |
| `hair_styles` | `20` | The hair styles, 1 to 252 (one byte), a 0.3.29K player may choose at character create: styles 1 to `hair_styles`, sent in LOGIN CONFIG, and style 0 (bald), which the client's create screen offers. The default is the original's (1 to 20). |
| `name_max_length` | `12` | The longest character name, 12 to 14 (the client keeps the value to that range [code: K `Packetproces.cpp` OP_LOGIN AC_CONFIG]), a 0.3.29K player may create, sent in LOGIN CONFIG. The shortest stays 4, the original's. The default is the original's 12. |
| `barber_price_per_level` | `20` | A 0.3.29K player's haircut costs the character's level times this, 0 to 64008 (two bytes), with no base price: the server sends both in BARBER OPEN, so the client's window shows what it charges, and offers `hair_styles` styles (at least 20, the client's own minimum) [code: K `Ctrl_barber.cpp`]. 20 is the official price [notes: "+ barber 20gold per lvl, cheap haircuts for all"]. A 0.0.28 player pays the original's 200 a level (200 at level 0), and that client is sent the original's BARBER OPEN. |
| `captcha_kills` | `0` | The captcha against bots: after this many npc kills (1 to 1000000) a 0.3.29K player is shown a five-letter captcha, and until it is answered that player's kills give no experience. 0 is off. The client checks the letters itself and sends the right ones; the server checks them again. |
| `captcha_reward_exp` | `100` | The experience a right captcha answer gives, 1 to 16194276; at least 1, since the client tells the server of an easy captcha's answer only when it carries a reward [code: K `Ctrl_captcha.cpp`]. The default is our choice [inferred]. |
| `boss_bars` | `on` | The boss bar: each hit on a boss npc, and its death, sends BOSS SYN1 to the 0.3.29K players on the map, which K draws as a health bar. `off` sends none, as 1.0.0; K then draws no bar. |
| `item_lookup` | `on` | The `#item` and `#npc` lookups: a 0.3.29K player's ADMIN GET is answered with ADMIN CONFIRM, the drops, shops, crafts, quests and spawns K lists. `off` takes the request with no reply and keeps the connection; K then shows nothing for it, since it waits for no answer [code: K `Packetoperations.cpp` RequestItemInfo]. |
| `hotswap` | `on` | Equipping a weapon or shield over a worn one puts the old one back in the inventory and sends PAPERDOLL SWAP. `off` refuses the equip with no reply, as the original does. K sends the first such equip; with no SWAP in answer, every later equip over a worn weapon or shield shows "This server not (yet) support item-hotswap, please unequip the equiped weapon first." (or shield) and is not sent, until the client is closed [code: K `Ctrl_inventory.cpp` UseItem, whose `equip_pending` is set by that first equip and never cleared, and `hotswap_supported`, set only by a SWAP (`Packetproces.cpp` OP_PAPERDOLL)]. The player takes the worn one off first, as on 1.0.0. With `on` the same holds after a first swap the server refuses for another reason (a cursed worn item, or a requirement the new one has): K's rule, not the server's. |
| `show_others_tp` | `off` | Other players' TP drain and TP recovery. `on` sends OTHERS TP (docs/server/PROTOCOL-EXT.md, "The others' TP (0.3.29K, family 200)") to the 0.3.29K players wherever the original tells others of the same player's HP: a TP-drain map's drain, to the players on the map, and a heal item's TP, to the players in view. An EO Verity client draws it as the other player's TP number and mana bar; the stock K ignores it. `off`, the default, sends the original's packets, byte for byte. A 0.0.28 connection is never sent it. ADAPTATIONS.md A-V03-TPOTHERS lists what is not shown because HP isn't (regeneration, an inn, a spell's cost). |

A 0.0.28 connection keeps the original's create limits, barber and experience whatever these say.

### [sln]

The Server Link Network (SLN) is the community list of Endless Online servers, at
https://apollo-games.com/SLN/sln.php/. With `enabled = on` the server checks in there as EOSERV, etheos and REOSERV
do, and answers what the SLN reads from the game port (ADAPTATIONS.md A-SLN). Everything here is off by default: a
server with no `[sln]` section sends nothing and answers exactly as before. Read the SLN's rules first
(https://apollo-games.com/SLN/sln.php/info): the name is the server's name only, the site is a web site (not a client
download), and bots must be marked. [OPERATING.md](../OPERATING.md), "List the server on the SLN", has the steps.

| key | default | meaning |
|---|---|---|
| `enabled` | `off` | `on` checks in with the SLN: once at start-up, then every `period`. Each check-in is an https GET on a thread of its own, so a slow or dead SLN never holds the game; each reply line is logged (`sln: ...`). It also turns on the answers the SLN reads: the online list before any login, with bots marked (below). Needs `[network] tcp_enabled = on` (the SLN connects over TCP) and a TLS build. |
| `url` | `https://apollo-games.com/SLN/sln.php/` | The SLN's address; the check-in goes to `<url>check?...`. It must be https: the SLN requires https of software outside the EOSERV brand. |
| `host` | empty | The host name that resolves to this server (`game.example.org`). The SLN's rules recommend one: it keeps the listing when the address changes. Empty: the SLN lists the address the check-in came from. |
| `port` | `tcp_port` | The game port the SLN connects to and lists; `tcp_port` (or empty) means the TCP listener's. Set it when a proxy or a forwarded port gives players another port. |
| `name` | `Untitled Server` | The server's name on the list: the name only, no version, event or advertising (the SLN's rules). |
| `site` | empty | The server's web site (the check-in's `url`). Not a client download: use `clienturl` for that. |
| `clienturl` | empty | Where to get or play the client: the page that plays in the browser, or a download. |
| `zone` | empty | `Test` for a server that is public but mostly for testing; empty is `Public`. The SLN treats any other unapproved zone as Public. |
| `period` | `600` | Seconds between check-ins, 45 to 900 (EOSERV's limits). The SLN may change it: a reply 104 sets the next wait, and a 300 `retry` sets the period itself until the next start. A failed check-in is tried again after 45 seconds. |
| `uptime` | `on` | Sends `uptime`: the seconds since the server started, for the SLN's uptime column. |
| `discord`, `facebook`, `twitter`, `youtube` | empty | The SLN's media links, each sent when set (a full URL). |
| `bot_accounts` | empty | Marks bots: a regular expression (ECMAScript, case-insensitive) that the whole account name must match, such as `vb[0-9]+` for `vb1`, `vb2`... The characters of those accounts are shown to the SLN with icon 20 in the online list, which the SLN's rules require of bots it should not count, and are left out of the Watchdog's counts (below). Players in the game still see them as players. Empty marks no one. Read only with `enabled = on`. |
| `ca_file` | empty | A PEM file of certificates to trust for the SLN's https, in place of the system's (Windows' certificate store, or OpenSSL's default paths elsewhere). Only for a private copy of the SLN or a test. |

What the SLN reads. The check-in names the server (`software=EO Verity`, `v` the VERSION file, the settings above,
and `clientmajorversion`/`clientminorversion` as REOSERV sends them: `0` and `3` when `[game] clients` serves 0.3.29,
`0` and `0` for 0.0.28 alone). It carries no player count. The SLN connects to the game port itself and reads the
online list before logging in, as EOSERV answers it with SLN on. The original answers the online list only to a player
in the game, so with `enabled = on`:

- PLAYERS REQUEST before the login gets the online list (raw reply 9, as the original's), built fresh, with a marked
  account's characters at icon 20, which the SLN leaves out of its count; PLAYERS LIST (the names alone, reply 11)
  leaves them out, having no icon to mark them with;
- the Watchdog's packets, which the original already answers before the login, mark them the same way, for when the
  SLN reads those: LIST shows a marked character with admin level 20, and REQUEST "S" counts neither them nor their
  peak in its online and peak numbers. The connections number is unchanged.

A player in the game who asks for the online list gets the original's list, bots and all, and the console's `status`
line, the window caption and the admin stats keep the original's counts.

## Environment overrides

Any key can be set from the environment, in the form `VERITY_<SECTION>_<KEY>`. For example:

```
VERITY_NETWORK_WS_PORT=8080
VERITY_NETWORK_TCP_ENABLED=off
VERITY_DATABASE_BACKEND=mysql
VERITY_DATABASE_MYSQL_HOST=db
```

`VERITY_DB_PASSWORD` also sets `mysql_password`, so the password never has to be stored in the settings file.
`VERITY_DB_PASSWORD_FILE` reads it from a file instead (Docker/Compose secrets; a trailing newline is ignored).

The environment wins over the file. This is how the Docker image is configured ([DOCKER.md](DOCKER.md)).

The password is never logged, and never shown by `status`.

## Start-up checks

The server refuses to start, and says why, when:

| message (abridged) | cause |
|---|---|
| `<file>:<line>: unknown key 'x' in [network]` | a misspelt key; the message names the file and line |
| `<file>:<line>: unknown section [x]` | a section other than server, network, database, security, game, v03 or sln |
| `<file>:<line>: not a port number (0-65535)` | a bad port |
| `<file>:<line>: expected on or off` | a bad switch value |
| `<file>:<line>: not an IP address` | a host name was given where an IP address is needed |
| `VERITY_...: ...` | the same errors, in an environment override |
| `tcp_enabled and ws_enabled are both off: nothing to listen on` | both listeners are off |
| `tcp_port and ws_port are both N on overlapping addresses` | the two listeners clash |
| `ws_port N is in forbid_ports`, `tcp_port N is in forbid_ports` | a configured port is forbidden |
| `trusted_proxies: 'x' is not an IP address or CIDR range`, `expected off, v1 or v2`, `ws_proxy_protocol needs trusted_proxies` | a bad proxy setting |
| `wss_enabled = on needs ws_enabled = on`, `... needs cert_file`, `cert_file '...' does not exist` | the TLS setup is incomplete |
| `wss_enabled = on, but this build has no TLS`, `backend = mysql, but this build has no MySQL backend` | the build lacks that part (VERITY_WITH_TLS, VERITY_WITH_MYSQL; both are on in the standard presets) |
| `sqlite_path '...' does not exist (create it with: verity-dbtool init ...)` | there is no database yet |
| `password_hash must be legacy or argon2id`, `<key> must be a whole number` | a bad [security] value |
| `[security] memory_kib must be from 8192 to 1048576, got N` (also `iterations ... 1 to 32`, `parallelism must be 1`) | an Argon2id parameter out of range |
| `[security] password_hash = argon2id needs the password_hash column` | run `verity-dbtool upgrade-schema` first |
| `clients must be 0.0.28, 0.3.29 or both` | a bad [game] value |
| `account_reply_timeout_s must be from 10 to 600 (the 0.3.29K client's range), got 'x'`, `skins must be from 1 to 12 ...`, `hair_styles must be from 1 to 252 ...`, `name_max_length must be from 12 to 14 ...`, `barber_price_per_level must be from 0 to 64008 ...`, `captcha_kills ...`, `captcha_reward_exp ...` | a bad [v03] value |
| `[game] clients serves 0.0.28 and 0.3.29, and the 0.0.28 client cannot read pub/<file>: N records, ...` | a mixed server with pub files the 0.0.28 client would misread: every part but the last must hold 900 records (250 for classes), as the 0.0.28 Pub Studio saves them; the 0.3 Pub Studio writes parts of any size |
| `pub/dta001.eaf: arena N ...` (or `: the file ...`) | the arena file (A-ARENAS) cannot be used: a bad tag, cut short, a count that does not match its arenas, a map not loaded from `maps/` (or past `maxmaps`), a tile outside its map, a map named twice. Fix the file in Data Studio, or remove it for the built-in arenas |
| `[sln] url must be https://...`, `[sln] period must be from 45 to 900`, `[sln] bot_accounts is not a regular expression`, `[sln] name must not be empty`, `[sln] enabled = on needs [network] tcp_enabled = on`, `[sln] enabled = on, but this build has no TLS`, `[sln] ca_file '...' does not exist` | an [sln] setting that cannot work |
| `cannot listen: tcp 0.0.0.0:8078: ...` | the port is taken or not allowed; the original also stopped then (FormCreate calls Terminate) |

The exit codes are:

- 2: the settings are wrong, or the arena file is refused;
- 3: a listener could not open;
- 1: the original code stopped during start-up.

## Behaviour kept from the original

- A client that sends the same request twice within about 25 ms of the first answer (or while the first is still running) gets no second reply: the database queue drops a query of the same player and type as the one it took last (SEMANTICS.md S-DBDEDUPE). The official client never does this; a custom client should wait for each answer.

## At run time

The start-up log names the database, the clients served, the arenas and the listeners in use:

```
[verity-server] database: sqlite ./data/endless_db.sqlite
[verity-server] clients: 0.0.28
[verity-server] arenas: built in (no pub/dta001.eaf)
[verity-server] listening: tcp 0.0.0.0:8078, ws 0.0.0.0:8079/
```

The console `status` command shows the window's panels, then the same two lines. The panels, as the original's window
showed them (src/game/MainForm.cpp, the status timer):

- `<n> con / <m> players (peak <p>)`: the open connections, the players in the game, and the most at once since the
  start.
- `<n> sql`: the original's database buffer, the statements queued for the database thread and not yet run
  (`Db_GetQueuedQueryCount`). The thread runs each as it comes, so it reads 0 whenever the database has caught up,
  as it nearly always has; a number that stays up means the database is slower than the game.
- `sent` and `received`: the bytes since the start, as `1.23 Mb` or `4.56 Kb`; `n/a` below one kilobyte, as
  the original's panels showed (`Server_FormatSentTraffic`, `Server_FormatReceivedTraffic`).
