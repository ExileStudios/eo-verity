# syntax=docker/dockerfile:1
#
# The LXC container template (docs/server/LXC.md): Debian 13 with systemd, the Linux server package's programs and
# the verity-server unit, written out as one tar of the root file system. verity-release stages EO Verity's files
# (the build context: usr/local/bin/, usr/share/verity/ and the unit, at their places in the container) and runs:
#
#   docker build -f server/lxc/Dockerfile --build-context lxc=server/lxc --build-arg SOURCE_DATE_EPOCH=N \
#     --output type=local,dest=DIR CONTEXT
#
# It then checks DIR/rootfs.tar, compresses it with xz and names it eo-verity-VERSION-lxc-amd64.tar.xz. The named
# context lxc (this folder) gives the files of the system itself; the main context only EO Verity's own.
#
# Debian 13, not 12: the Linux programs are built on Ubuntu 24.04 and need glibc 2.39 (Debian 12 has 2.36).

ARG DEBIAN=debian:trixie-slim

FROM ${DEBIAN} AS system
ENV DEBIAN_FRONTEND=noninteractive
# systemd-sysv: /sbin/init. ifupdown, dhcpcd-base, iproute2: eth0 from /etc/network/interfaces, which Proxmox VE
# writes for its container's network and which asks for DHCP under Incus and plain LXC. libquadmath0: as the Docker
# image (Boost's charconv links it). Nothing else: no ssh server, no editor, no locales.
RUN apt-get update \
 && apt-get install -y --no-install-recommends systemd systemd-sysv ifupdown dhcpcd-base iproute2 libquadmath0 \
 && apt-get clean \
 && rm -rf /var/lib/apt/lists/* /var/cache/apt/* /var/cache/debconf/*-old /var/lib/dpkg/*-old \
 && find /var/log -type f -delete
# The server's user, as in the Docker image (uid 10001), and the server folder the operator fills.
RUN useradd --system --uid 10001 --user-group --home-dir /srv/eo --shell /usr/sbin/nologin verity \
 && mkdir -p /srv/eo \
 && chown verity:verity /srv/eo \
 && chmod 750 /srv/eo
COPY . /payload/
# ifupdown alone manages the network: Debian 13's systemd starts systemd-networkd too, and two managers of eth0 would
# fight over it, so networkd is masked (`systemctl unmask` brings it back for an operator who wants it instead).
RUN cp -R --no-preserve=mode,ownership /payload/. / \
 && rm -rf /payload \
 && chmod 755 /usr/local/bin/verity-server /usr/local/bin/verity-dbtool /usr/local/bin/verity-worldtool \
 && systemctl enable verity-server.service \
 && systemctl mask systemd-networkd.service systemd-networkd.socket systemd-networkd-wait-online.service

FROM ${DEBIAN} AS pack
ARG SOURCE_DATE_EPOCH=0
COPY --from=system / /rootfs/
COPY --from=lxc interfaces /interfaces
# The container's own identity starts empty: systemd makes /etc/machine-id at first boot; Proxmox VE and Incus write
# the host name, DHCP or Proxmox VE resolv.conf. Nothing of the build's container is kept (/dev, /proc, /run, /tmp).
# The two tests stop the build if the copy lost an owner or a set-user-id bit.
RUN set -eu; r=/rootfs; \
    test "$(stat -c %u "$r/srv/eo")" = 10001; \
    test -u "$r/usr/bin/su"; \
    rm -f "$r/etc/machine-id" "$r/var/lib/dbus/machine-id" "$r/.dockerenv"; \
    find "$r/dev" "$r/proc" "$r/sys" "$r/run" "$r/tmp" "$r/var/tmp" -mindepth 1 -delete; \
    echo eo-verity > "$r/etc/hostname"; \
    printf '127.0.0.1\tlocalhost\n127.0.1.1\teo-verity\n::1\tlocalhost ip6-localhost ip6-loopback\n' > "$r/etc/hosts"; \
    : > "$r/etc/resolv.conf"; \
    cp /interfaces "$r/etc/network/interfaces"; \
    tar --create --file=/rootfs.tar --directory="$r" --sort=name --numeric-owner --format=gnu \
        --mtime="@${SOURCE_DATE_EPOCH}" .

FROM scratch AS rootfs
COPY --from=pack /rootfs.tar /
