# The server in Docker

`server/docker/Dockerfile` builds the server on Ubuntu 24.04 with gcc (preset `linux-gcc-image`: Release, with MySQL and
wss built in, no tests). It produces a small runtime image holding `verity-server` and `verity-dbtool`.

```
docker build -f server/docker/Dockerfile -t verity-server .            # from the repository root
docker build -f server/docker/Dockerfile --build-arg JOBS=4 -t verity-server .
```

`JOBS` (default 2) bounds the parallel compiles, so the build uses at most that many CPUs. The vcpkg dependencies sit
in their own stage (`deps`), so changing the server's code does not rebuild them.

## The server folder

The image holds no game data. Mount a server folder at `/srv/eo`. It holds:

- the 0.0.28 GameServer runtime files: `config/server.ini`, `config/news.ini`, `maps/`, `pub/`, `quests/`, `cache/`;
- `data/`, for the SQLite database;
- `logs/`, for the server's logs (boot.log and the others the 0.0.28 server writes). The server makes it when it is
  not there; it fails at start-up with a message naming the folder when it cannot.

The container runs as the unprivileged user `verity` (uid 10001), and that user must be able to write the folder.
Hand the folder over first (`verity-dbtool init` makes `data/` and the server makes `logs/` when they are not there):

```
chown -R 10001 /path/to/server
```

Create the database once:

```
docker run --rm -v /path/to/server:/srv/eo --entrypoint verity-dbtool verity-server init data/endless_db.sqlite
```

Then run the server:

```
docker run -d --name eo -v /path/to/server:/srv/eo -p 8078:8078 -p 8079:8079 \
  -e VERITY_NETWORK_TCP_PORT=8078 verity-server
```

Without `VERITY_NETWORK_TCP_PORT` the server listens on server.ini's `Port` (as the original does), and `-p` must
publish that port instead.

**Players' addresses.** The original lets an address other than 127.0.0.1 connect only once every 12 seconds
(`Logins::HandleAddress`), and logs and bans by address. The server must therefore see each player's own address:

- On Linux, Docker's port publishing keeps the client's address; this is the normal case.
- Docker Desktop (Windows, macOS) and Docker's userland proxy hand the server their own address instead (the
  gateway's, such as 172.17.0.1), so every player shares one address and one 12-second slot. There, use host
  networking (`--network host`, Linux) or run the server outside the container.
- A reverse proxy or load balancer in front of the container also hides the address, but it can pass it on: list it
  in `trusted_proxies` and let it send `X-Forwarded-For` (WebSocket) or a PROXY protocol header (TCP). CONFIG.md
  "Behind a proxy" has nginx and Caddy examples. For a proxy container on the same Docker network:
  `-e VERITY_NETWORK_TRUSTED_PROXIES=172.16.0.0/12`, or the proxy's own address. Never list the Docker gateway when
  players reach the server through Docker Desktop's forwarding: every player would then be trusted to name their
  own address.

## Settings

Every key of `config/verity.ini` ([CONFIG.md](CONFIG.md)) can be given as an environment variable, which wins over the
file. The common ones are:

| variable | example | meaning |
|---|---|---|
| `VERITY_NETWORK_TCP_ENABLED` | `off` | WebSocket-only server |
| `VERITY_NETWORK_TCP_PORT` | `8078` | instead of server.ini's port |
| `VERITY_NETWORK_WS_ENABLED` | `off` | TCP-only server |
| `VERITY_NETWORK_WS_PORT` | `8079` | |
| `VERITY_NETWORK_WS_PATH` | `/eo` | behind a reverse proxy |
| `VERITY_NETWORK_WSS_ENABLED` | `on` | with `VERITY_NETWORK_CERT_FILE` and `VERITY_NETWORK_KEY_FILE` pointing at mounted PEM files |
| `VERITY_DATABASE_BACKEND` | `mysql` | MariaDB/MySQL instead of SQLite |
| `VERITY_DATABASE_MYSQL_HOST` | `db` | another container's name |
| `VERITY_DATABASE_MYSQL_USER` | `eo` | |
| `VERITY_DB_PASSWORD` | (secret) | the MySQL password |
| `VERITY_DB_PASSWORD_FILE` | `/run/secrets/db_password` | the MySQL password read from a file (Docker/Compose secrets); a trailing newline is ignored |
| `VERITY_SERVER_TICK_MS` | `10` | the game timer's period; the default 15.625 is the speed the original ran at, 10 runs it about 1.56x faster |

Example with MariaDB. Create the tables once with `server/sql/schema.mysql.sql` (copied into the image at
`/usr/share/verity/sql/`):

```
docker run -d --name eo -v /path/to/server:/srv/eo -p 8078:8078 -p 8079:8079 \
  -e VERITY_DATABASE_BACKEND=mysql -e VERITY_DATABASE_MYSQL_HOST=db -e VERITY_DATABASE_MYSQL_USER=eo \
  -e VERITY_DB_PASSWORD_FILE=/run/secrets/db_password -v /path/to/db_password:/run/secrets/db_password:ro \
  verity-server
```

## Stopping

`docker stop` sends SIGTERM. The server then runs what closing the original's window did: every player is told, the
game is saved, and the server exits. Allow it the default 10 s or more (`docker stop -t 30`).

The console (`status`, `shutdown`) is on stdin:

```
docker run -it ...
docker attach eo
```

## Linux builds and tests

The `deps` stage doubles as the Linux build container for the test suite. The checkout is mounted read-only:

```
docker build -f server/docker/Dockerfile --target deps -t verity-server-deps .
docker run --rm --cpus=2 -v "$PWD:/src:ro" verity-server-deps sh /src/server/docker/linux-test.sh linux-gcc
docker run --rm --cpus=2 -v "$PWD:/src:ro" verity-server-deps sh /src/server/docker/linux-test.sh linux-clang
```
