# EO Verity server in an LXC container: quick start

This container is Debian 13 with the EO Verity game server, `verity-server`, its database tool, `verity-dbtool`, and
the world tool, `verity-worldtool`, in `/usr/local/bin/`. systemd starts the server with the unit `verity-server`.
The container holds no game data: you put your own copy of the 0.0.28 GameServer folder (`config/server.ini`,
`maps/`, `pub/`, `quests/` and the rest) in `/srv/eo`. The full guide is `docs/server/LXC.md` in the EO Verity source.

This folder (`/usr/share/verity/`) also holds `verity.example.ini`, the database schemas (`sql/`), the presets
(`presets/`), the migration guide (`MIGRATING_FROM_EOSERV.md`), the changelog and the licences.

## Start

Inside the container, as root (`pct enter ID` on Proxmox VE, `incus shell NAME` on Incus):

1. Put the GameServer folder's contents in `/srv/eo`, so that `/srv/eo/config/server.ini` exists, and hand the folder
   to the server's user:

   ```
   chown -R verity:verity /srv/eo
   ```

2. Create the database once:

   ```
   cd /srv/eo
   runuser -u verity -- mkdir -p data logs
   runuser -u verity -- verity-dbtool init data/endless_db.sqlite
   ```

3. Start the server:

   ```
   systemctl start verity-server
   systemctl status verity-server
   journalctl -u verity-server -f
   ```

   It listens on TCP port 8078 and on WebSocket port 8079. From now on it starts with the container.

## Settings

- `config/verity.ini` in `/srv/eo`: copy `/usr/share/verity/verity.example.ini` there and change what you need
  (every key has a default). For the 0.3.29K client, use the lines of `presets/0.3.29k/verity.ini.fragment`.
- The two ports are set in the unit, as the Docker image's Compose file sets them. To change them, or to set any
  other key from the environment (`VERITY_SECTION_KEY`):

  ```
  systemctl edit verity-server
  ```

  and add, for example:

  ```
  [Service]
  Environment=VERITY_NETWORK_TCP_PORT=8420
  ```

  then `systemctl restart verity-server`.

`systemctl stop verity-server` tells every player, saves the game and stops the server. The console's commands
(`status`, `shutdown`) are not on a terminal here: the server's log is in the journal and in `/srv/eo/logs/`.
