# The server in an LXC container

From 1.3.0 each release has an LXC container template: `eo-verity-<version>-lxc-amd64.tar.xz`. It is a Debian 13
root file system with systemd, the Linux server package's `verity-server`, `verity-dbtool` and `verity-worldtool`,
and a systemd unit, `verity-server`, that starts the server. Like the Docker image ([DOCKER.md](DOCKER.md)) it holds
no game data: you put your own 0.0.28 GameServer folder into the container.

The same file is both a Proxmox VE (9 or newer) CT template and an Incus root file system. Incus also needs the
image's metadata, the small `eo-verity-<version>-lxc-incus-metadata.tar.xz` beside it. Both are listed in the
release's `SHA256SUMS`.

## What is in the container

The folders and the settings are the Linux package's and the Docker image's:

| path | what it is |
| --- | --- |
| `/usr/local/bin/` | `verity-server`, `verity-dbtool`, `verity-worldtool` |
| `/usr/share/verity/` | `QUICKSTART.md`, `verity.example.ini`, `sql/`, `presets/`, the migration guide |
| `/usr/lib/systemd/system/verity-server.service` | the unit, enabled |
| `/srv/eo` | the server folder, empty, owned by the user `verity` (uid 10001, as in the Docker image) |

`/usr/share/verity/` also holds the changelog and the licences; `MANIFEST.txt` lists the SHA-256 of each of EO
Verity's files in the container.

The unit runs `verity-server --root /srv/eo` as `verity`. It sets `VERITY_NETWORK_TCP_PORT=8078` and
`VERITY_NETWORK_WS_PORT=8079`, as compose.yml does, so the server listens on 8078 (TCP) and 8079 (WebSocket) whatever
server.ini's `Port` says. Until `/srv/eo/config/server.ini` exists the unit is skipped at boot, not failed. A crash,
or the console's `restart`, starts it again; `systemctl stop` saves the game first (DOCKER.md, "Stopping").

The rest is Debian 13 (trixie) at its smallest: systemd, `ifupdown` with a DHCP client for the network, and
`libquadmath0`, which the server needs. There is no ssh server. Debian 13 rather than 12 because the Linux programs
need glibc 2.39 or later (Debian 12 has 2.36). `apt` is there for Debian's security updates
(`apt update && apt upgrade`).

## Proxmox VE

The template needs Proxmox VE 9 or newer. Proxmox VE 8 refuses it: `pct create` stops with "unsupported debian
version '13.x'", because Proxmox VE 8 knows Debian only up to 12, and the template has to be Debian 13 for its glibc.

Download the template into the node's template storage (`local` here), then make the container from it. In the GUI:
upload the file in local > CT Templates, then Create CT. Or on the node's shell:

```
VERSION=$(curl -fsSL https://api.github.com/repos/ExileStudios/eo-verity/releases/latest | sed -n 's/.*"tag_name": *"v\([^"]*\)".*/\1/p')
# or pin a release: VERSION=1.3.2
cd /var/lib/vz/template/cache
wget https://github.com/ExileStudios/eo-verity/releases/download/v$VERSION/eo-verity-$VERSION-lxc-amd64.tar.xz
pct create 120 local:vztmpl/eo-verity-$VERSION-lxc-amd64.tar.xz --hostname eo --unprivileged 1 \
    --features nesting=1 --memory 1024 --rootfs local-lvm:4 --net0 name=eth0,bridge=vmbr0,ip=dhcp
pct start 120
```

The first line looks up the newest release on GitHub; to install another, set `VERSION` to it instead, as the comment
below it shows.

Keep `nesting=1` on (the GUI's Create CT turns it on for an unprivileged container; `pct create` does not). Without
it Debian 13's systemd cannot mount `/tmp`, `/run/lock` and the like in an unprivileged container, and those units
fail at boot.

Proxmox VE writes the container's network, host name and root password as it does for its own Debian templates.
Copy the game data in from the node (`pct push` takes one file, so push a tar of the folder):

```
tar -C /path/to/server -czf /tmp/server.tar.gz .
pct push 120 /tmp/server.tar.gz /tmp/server.tar.gz
pct exec 120 -- tar -C /srv/eo -xzf /tmp/server.tar.gz
```

Or mount the folder from the node instead (`pct set 120 -mp0 /path/to/server,mp=/srv/eo`). In an unprivileged
container uid 10001 is uid 110001 on the node, so the node's folder must belong to that uid:
`chown -R 110001:110001 /path/to/server`.

Then follow "Start the server" below, from `pct enter 120`. To run one of the programs with `pct exec` instead, give
its full path (`pct exec 120 -- /usr/local/bin/verity-dbtool ...`): `pct exec` does not use a login shell's `PATH`.

## Incus

Download the two files, import them as one image, then launch it:

```
VERSION=$(curl -fsSL https://api.github.com/repos/ExileStudios/eo-verity/releases/latest | sed -n 's/.*"tag_name": *"v\([^"]*\)".*/\1/p')
# or pin a release: VERSION=1.3.2
wget https://github.com/ExileStudios/eo-verity/releases/download/v$VERSION/eo-verity-$VERSION-lxc-amd64.tar.xz
wget https://github.com/ExileStudios/eo-verity/releases/download/v$VERSION/eo-verity-$VERSION-lxc-incus-metadata.tar.xz
incus image import eo-verity-$VERSION-lxc-incus-metadata.tar.xz eo-verity-$VERSION-lxc-amd64.tar.xz --alias eo-verity
incus launch eo-verity eo -c security.nesting=true
```

Keep `security.nesting=true`, as on Proxmox VE: Debian 13's systemd sandboxes its own services (the journal among
them) with mounts that Incus's AppArmor profile for a container refuses without it, and the boot then never finishes.

The container takes its host name from its Incus name and asks for its address by DHCP on `eth0`. Copy the game data
in (`incus file push -r /path/to/server/. eo/srv/eo/`), or mount the folder with uid shifting:

```
incus config device add eo server disk source=/path/to/server path=/srv/eo shift=true
```

Then follow "Start the server" below, from `incus shell eo`. To reach the server from outside the host, add a proxy
device (`incus config device add eo tcp proxy listen=tcp:0.0.0.0:8078 connect=tcp:127.0.0.1:8078`), or put the
container on a bridged network. A proxy device hands the server its own address unless it is set up with
`proxy_protocol=true` and `trusted_proxies` (DOCKER.md, "Players' addresses").

LXD takes the same two files (`lxc image import ...`, `lxc launch ... -c security.nesting=true`).

## Start the server

Inside the container, as root:

```
chown -R verity:verity /srv/eo
cd /srv/eo
runuser -u verity -- mkdir -p data logs
runuser -u verity -- verity-dbtool init data/endless_db.sqlite
systemctl start verity-server
systemctl status verity-server
```

`/srv/eo/config/server.ini` must be there first. From then on the server starts with the container. Its output is
in the journal (`journalctl -u verity-server -f`) and in `/srv/eo/logs/`.

## The network, and what a boot looks like

`eth0` takes its address by DHCP (on Proxmox VE, what `--net0` says), through ifupdown; `systemd-networkd` is masked,
so that only one of them manages it. On a bridge with no DHCP server the boot waits
dhcpcd's 30 seconds for an answer, then carries on while dhcpcd keeps asking in the background, and the server starts
as usual: it listens on every address the container has, 127.0.0.1 too. `ip -br addr` then shows `eth0` without an
address, or with only a `169.254.x.x` one. For a fixed address, change `/etc/network/interfaces` (Incus, plain LXC) or
`--net0 ...,ip=ADDRESS/24,gw=GATEWAY` (Proxmox VE).

The unit is ordered after `network.target` only: it waits for that step, and at shutdown it stops, saving the game,
before the network goes down; it never waits for an address. With the database on another host, make it wait for one
(`systemctl edit verity-server`):

```
[Unit]
Wants=network-online.target
After=network-online.target
```

`systemctl is-system-running` may say `degraded` rather than `running`. In an unprivileged Proxmox VE container
`systemctl --failed` lists `sys-kernel-config.mount`, `sys-kernel-debug.mount` and `systemd-modules-load.service`: a
container may not mount those or load kernel modules, and the server needs none of it.

## Settings

- **config/verity.ini.** `cp /usr/share/verity/verity.example.ini /srv/eo/config/verity.ini` and change what you need
  ([CONFIG.md](CONFIG.md)); for 0.3.29K use the lines of `/usr/share/verity/presets/0.3.29k/verity.ini.fragment`.
  `systemctl restart verity-server` applies it.
- **The unit's environment.** Every key of `config/verity.ini` can be set as `VERITY_<SECTION>_<KEY>`, which wins over
  the file (DOCKER.md, "Settings"). `systemctl edit verity-server` opens a drop-in for the unit, for example:

  ```
  [Service]
  Environment=VERITY_NETWORK_TCP_PORT=8420
  Environment=VERITY_DATABASE_BACKEND=mysql
  Environment=VERITY_DATABASE_MYSQL_HOST=10.0.0.5
  Environment=VERITY_DB_PASSWORD_FILE=/etc/verity/db_password
  ```

  Keep a password in a file only root and `verity` can read, never in the drop-in itself.
- **Players' addresses.** Without a NAT or proxy in between, the server sees each player's own address, as the original
  needs (DOCKER.md, "Players' addresses"). Behind a proxy, list it in `trusted_proxies`.

## How it is built and checked

`verity-release` builds the template with the Linux packages (`verity-release lxc` builds it alone). It stages EO
Verity's files, builds the root file system in Docker (`server/lxc/Dockerfile`, from `debian:trixie-slim`), and checks
the result before it compresses it:

- the release's deny-list on every file in the image, and an allow-list of where files may be;
- systemd as `/sbin/init`, Debian's `os-release` and `debian_version`, the unit enabled, the programs root's and
  executable, `/srv/eo` the server user's;
- no device nodes and nothing in `/dev`, `/proc`, `/sys`, `/run` or `/tmp`; no `/etc/machine-id` (systemd makes it at
  first boot, so no two containers share one) and no ssh host keys;
- EO Verity's files as `MANIFEST.txt` lists them.

`verity-release --verify` runs the same checks on a downloaded template. The Debian packages come from Debian's
mirror at build time, so two builds on different days differ in Debian's files; EO Verity's files and the tar's order
and times do not.

The workflow `.github/workflows/lxc.yml` builds the template as the release does and boots it three ways: under Incus,
under plain LXC (the runtime Proxmox VE's `pct` drives), and on Proxmox VE 9.3 itself, installed unattended in a
virtual machine, with `pct create` and `pct start`. Each time a world made from the world tool's fixtures goes into
`/srv/eo` (nothing licensed), and the check (`server/lxc/check-container.sh`) proves that systemd starts
`verity-server` and that both ports answer inside the container; then the container restarts, and systemd must start
the server at boot by itself. Under plain LXC it runs twice: on a bridge with DHCP and on one without. Each
container is made with nesting on, as this guide says. The GUI's Create
CT has not been tested.
