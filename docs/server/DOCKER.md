# The server in Docker

`server/docker/Dockerfile` builds the server on Ubuntu 24.04 with gcc (preset `linux-gcc-image`: Release, with MySQL and
wss built in, no tests). It produces a small runtime image holding `verity-server` and `verity-dbtool`.

On Proxmox VE or Incus, the release's LXC container template runs the same programs with the same folder and
settings, started by systemd: [LXC.md](LXC.md).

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

Example with a MariaDB of your own. Make its database, tables and user once with `verity-dbtool setup --mysql`
(CONFIG.md, "Moving data"), then:

```
docker run -d --name eo -v /path/to/server:/srv/eo -p 8078:8078 -p 8079:8079 \
  -e VERITY_DATABASE_BACKEND=mysql -e VERITY_DATABASE_MYSQL_HOST=db -e VERITY_DATABASE_MYSQL_USER=verity \
  -e VERITY_DB_PASSWORD_FILE=/run/secrets/db_password -v /path/to/db_password:/run/secrets/db_password:ro \
  verity-server
```

## MariaDB with Compose

`server/docker/compose.yml` runs the server on MariaDB 11.4 (an LTS line, pinned to its exact release), in three
services:

| service | what it does |
|---|---|
| `db` | MariaDB, its data in the volume `db_data`. It is reached only on the Compose network: no port of it is published |
| `setup` | once, after `db` is healthy: `verity-dbtool setup --mysql` makes the database (latin1), every table, and the user `verity` with SELECT, INSERT, UPDATE and DELETE only. Running it again changes nothing |
| `server` | `verity-server` on that database, as `verity`, after `setup` has finished without an error |

The passwords are files in `server/docker/secrets/`, which git ignores; they never go into the repository, an image or
an environment variable. MariaDB's entrypoint reads its file as the `mysql` user and the server's image runs as uid
10001, so the files must be readable inside the containers; keep the folder itself closed:

```
cd server/docker
mkdir -m 700 secrets
openssl rand -hex 24 > secrets/db_root_password
openssl rand -hex 24 > secrets/db_password
chmod 444 secrets/db_root_password secrets/db_password
VERITY_SERVER_DIR=/path/to/server docker compose up -d     # builds verity-server the first time
```

- Write each file with a plain `\n` ending, or none. MariaDB's entrypoint keeps a `\r`, so a file saved with a
  Windows `\r\n` ending gives root a password with a carriage return in it, and setup is then refused.
- `db_root_password` is MariaDB's root password. Only `db` and `setup` see it; the server holds only `db_password`,
  the password of the user that can read and write the tables and do nothing else.
- `VERITY_SERVER_DIR` is the server folder (The server folder, above), owned by uid 10001.
- The game's ports are published on **127.0.0.1 only**: `VERITY_TCP_PORT` (default 8078) and `VERITY_WS_PORT`
  (default 8079) are the host's side. Inside the container the server always listens on 8078 and 8079: compose.yml
  sets `VERITY_NETWORK_TCP_PORT` and `VERITY_NETWORK_WS_PORT`, which win over server.ini's `Port` and verity.ini
  (Settings, above), so a server folder whose server.ini says `Port = 8420` is still reached on the published port.
  Its players then connect to the host's `VERITY_TCP_PORT`, not to 8420. Players reach them through a reverse proxy on
  the same host (CONFIG.md, "Behind a proxy"), which passes their addresses on. To publish a port to the network
  instead, change its line in compose.yml to `"8078:8078"` on purpose, and read "Players' addresses" above first.
- MySQL 8 cannot take `db`'s place: it has no `ENCODE()`/`DECODE()`, which the original's login query calls. `setup`
  tries the function and stops with exit code 4 on such a server.
- `docker compose run --rm setup --check` reports whether the database is ready, and changes nothing.
- An import from EOSERV, etheos or REOSERV (EOSERV_IMPORT.md) runs as one more one-shot, with the source mounted
  read-only and the server stopped (`docker compose stop server`):

  ```
  docker compose run --rm -v /path/to/eoserv:/src:ro --entrypoint verity-dbtool server \
    import-eoserv --from sqlite:/src/database.sdb --source-dir /src --config config/verity.ini --dry-run
  ```

  The server service's environment names the database, its user and its password file, so `config/verity.ini`
  needs none of those keys, and may be missing. A load that stops part-way is finished with the same command and
  `--resume` (CONFIG.md, "Moving data").

### From a release

The release's `eo-verity-<version>-server-linux-x64.tar.gz` holds the same `verity-server` and `verity-dbtool` a source
build makes (verity-release builds them with `Dockerfile`'s stage `release-bin`), and the Compose files beside them:

```
eo-verity-<version>-server-linux-x64/
  verity-server, verity-dbtool, config/verity.example.ini, sql/
  .dockerignore                      only the programs, config/verity.example.ini and sql/ go to the image build
  docker/compose.yml, compose.release.yml, Dockerfile.release, Dockerfile.release.dockerignore
```

`Dockerfile.release` puts the programs into the same runtime image as `Dockerfile`'s, with nothing compiled, which
takes seconds instead of a full build. `compose.release.yml` points the stack at it. From the unpacked folder:

```
VERSION=1.3.1
tar xzf eo-verity-$VERSION-server-linux-x64.tar.gz
cd eo-verity-$VERSION-server-linux-x64/docker
mkdir -m 700 secrets                                        # the two password files, as above
openssl rand -hex 24 > secrets/db_root_password
openssl rand -hex 24 > secrets/db_password
chmod 444 secrets/db_root_password secrets/db_password
VERITY_SERVER_DIR=/path/to/server docker compose -f compose.yml -f compose.release.yml up -d
```

The image is built from the folder above `docker/` (`..`). `VERITY_RELEASE_DIR` names another unpacked release folder
instead, for instance when running from a checkout's `server/docker`; that folder needs the release's `.dockerignore`
too, or every file in it is sent to the builder (none of them goes into the image). Without Compose, from `docker/`:
`docker build -f Dockerfile.release --build-context release=.. -t verity-server:release .`. `setup --mysql` needs a
release of 1.3.0 or later.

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
