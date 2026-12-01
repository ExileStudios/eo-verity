# EO Verity server: quick start

This package holds the EO Verity game server, `verity-server`, its database tool, `verity-dbtool`, and the world
tool, `verity-worldtool` (`verity-worldtool --help`; the migration guide below uses it). It holds no game data: you
need your own copy of the 0.0.28 GameServer folder (`config/server.ini`, `maps/`, `pub/`, `quests/` and the rest).

Moving a server from EOSERV, etheos or REOSERV? Follow `MIGRATING_FROM_EOSERV.md`, beside this file, step by step.

## Requirements

- **Windows:** Windows 10 or later, x64, with the Microsoft Visual C++ Redistributable for Visual Studio 2015-2022
  (x64) installed.
- **Linux:** x64 with glibc 2.39 or later (Ubuntu 24.04, Debian 13 or newer) and `libquadmath0`
  (`sudo apt install libquadmath0`).

## Start

1. Copy `verity-server` and `verity-dbtool` (`.exe` on Windows) into your GameServer folder, beside `config/`. The
   folder needs a `logs/` folder (the original's has one; create it if yours does not): without it the server stops
   at start-up with exit code 3.
2. Create the database once, in a `data/` folder (`verity-dbtool` does not create the folder):

   ```
   mkdir data
   verity-dbtool init data/endless_db.sqlite
   ```

   For MariaDB or MySQL instead, create the tables with `sql/schema.mysql.sql` and set `backend = mysql` in
   `config/verity.ini`.
3. Optional: copy `config/verity.example.ini` from this package to `config/verity.ini` and change what you need.
   Every key has a default, and any key can come from the environment instead (`VERITY_NETWORK_WS_PORT=8080`;
   the MySQL password as `VERITY_DB_PASSWORD`). For the 0.3.29K client, put the lines of
   `presets/0.3.29k/verity.ini.fragment` from this package in place of the `[game]` and `[v03]` sections there.
4. Start the server from that folder:

   ```
   verity-server
   ```

   It listens on `server.ini`'s TCP port and on WebSocket port 8079 for the browser. Type `status` or `shutdown` at
   its console. `verity-server --root <folder>` runs it from elsewhere.

`verity-server --version` and `verity-dbtool --version` print the version; the server also logs it at start-up.

## Docker

The Linux package also holds `docker/`: a Compose stack (`compose.yml`, `compose.release.yml`) and
`Dockerfile.release`, which build the server's image from this package's own `verity-server` and `verity-dbtool`,
with nothing compiled, and run it on MariaDB. The image is built from this folder (the stack's `..`, seen from
`docker/`), so nothing needs to say where the release is; the `.dockerignore` beside this file keeps
`docker/secrets/` out of that build.

From this folder:

1. `cd docker`
2. Create the two database secrets in `docker/secrets/`, as `docs/server/DOCKER.md` of the EO Verity source
   describes ("From a release"). They never go into an image.
3. Start the stack, naming your GameServer folder:

   ```
   VERITY_SERVER_DIR=/path/to/server docker compose -f compose.yml -f compose.release.yml up -d
   ```

The game's ports are published on 127.0.0.1 only; DOCKER.md says how to open them, and how to stop the stack.

## LXC (Proxmox VE, Incus)

From 1.3.0 the release also has `eo-verity-<version>-lxc-amd64.tar.xz`: a container template holding these
programs and a systemd unit that starts the server, for Proxmox VE 9 or newer (as a CT template) and Incus (with
`eo-verity-<version>-lxc-incus-metadata.tar.xz`). `docs/server/LXC.md` of the EO Verity source says how to import
it and put the game data in.

## Players in the browser

Players reach the server through the web package (`eo-verity-<version>-web.zip`), served by your site. For https,
either put a reverse proxy (nginx, Caddy) in front of the WebSocket port, or set `wss_enabled = on` with `cert_file`
and `key_file` in `config/verity.ini`. The proxy settings (`ws_bind`, `ws_path`, `trusted_proxies`) are described in
`config/verity.example.ini`.

## Upgrading

Read `CHANGELOG.md` for what changed and anything you must do. Back up `data/` (or your MySQL database) first.
