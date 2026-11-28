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
| `licence` | `off` | `on` turns on the original licence check: the listener opens only with a valid serial for the machine (SEMANTICS.md S-LICENCE). |
| `log_level` | `info` | `debug` also logs, for each connection through a trusted proxy, the client address it was given. |
| `refused_step_refresh` | `on` | A step the server refuses because an npc stands on the tile gets a refresh (`OP_REFRESH AC_RESULT`, the reply F12 gets), so the client is put back where the server has the player. The client walks onto tiles it saw free, and an npc that moved there first is the usual way a client ends up a tile off; the original refused such a step without a word, and the player stayed off until F12 or until more than 3 tiles apart. `off` keeps the original's silence, byte for byte (ADAPTATIONS.md A-STEPSYNC). |
| `tick_ms` | `15.625` | The game timer's period, from 1 to 1000 ms; fractions are allowed. `15.625` (64 Hz) is the speed the original actually ran at: its 10 ms timer ticked every 15.625 ms on a standard Windows host. `10` is the rate the code requests, about 1.56x faster than the original ran: NPCs, regeneration, the login guard and every other timer. The value gives the same speed on Windows, Linux and Docker (SEMANTICS.md S-TIMER). Now() reads the clock in whole steps of the same period, as GetLocalTime did on the host the original ran on (SEMANTICS.md S-NOW). |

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
| `sqlite_path` | `./data/endless_db.sqlite` | The SQLite file. Create it with `verity-dbtool init <file>`. |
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
  - A missing dump, database or backup is named and nothing is made: exit code 5 for what a command reads, 4 for the
    database it changes (SCHEMA.md, "Tools").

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
minimum (19 MiB, 2 passes, 1 lane).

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

Hashing runs on the game loop, like every other part of a login. One hash at the defaults takes tens of milliseconds;
raise `memory_kib` and `iterations` only as far as your logins per second allow.

Switching back to `legacy` is possible, but accounts created or hashed under argon2id have no legacy value and
cannot log in until they are restored from a backup.

Passwords and hashes are never logged; the start-up log names the scheme and its parameters only.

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
| `<file>:<line>: unknown section [x]` | a section other than server, network, database or security |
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
| `cannot listen: tcp 0.0.0.0:8078: ...` | the port is taken or not allowed; the original also stopped then (FormCreate calls Terminate) |

The exit codes are:

- 2: the settings are wrong;
- 3: a listener could not open;
- 1: the original code stopped during start-up.

## Behaviour kept from the original

- A client that sends the same request twice within about 25 ms of the first answer (or while the first is still running) gets no second reply: the database queue drops a query of the same player and type as the one it took last (SEMANTICS.md S-DBDEDUPE). The official client never does this; a custom client should wait for each answer.

## At run time

The start-up log names the database and the listeners in use:

```
[verity-server] database: sqlite ./data/endless_db.sqlite
[verity-server] listening: tcp 0.0.0.0:8078, ws 0.0.0.0:8079/
```

The console `status` command shows the window's panels, then the same two lines.
