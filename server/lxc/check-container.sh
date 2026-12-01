#!/bin/sh
# The LXC template's boot check (.github/workflows/lxc.yml), run as root inside a container made from it, under Incus,
# plain LXC or Proxmox VE. Its own folder (/root/ci) holds the world tool's fixture worlds (verity-worldfixture DIR base
# eoserv): nothing licensed. It follows docs/server/LXC.md: the world goes into /srv/eo, the database is made, systemd
# starts verity-server, and both ports must answer inside the container. Exit 0 when they do.
#
#   sh check-container.sh            the first boot: the world in, the database made, the server started and stopped
#   sh check-container.sh --reboot   after the container restarted with that world: systemd started the server itself
#
# Every step that could wait has its own time limit, and a failure prints what systemd was doing (its jobs, the failed
# units, the addresses, the boot's journal), so a hang cannot silently use up the job.
#
# The folder is not under /tmp: Debian 13 mounts a tmpfs on /tmp at boot (tmp.mount), which would hide what was put
# there before it. The PATH is set here because under `pct exec` it lacked /usr/local/bin, where the programs are.
set -eu
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
ci=$(cd "$(dirname "$0")" && pwd)
mode=${1:-first}
say() { echo "check $(date -u +%T): $*"; }
limit() { timeout -k 5 "$@"; }

dump() {
    echo "check: --- what the container was doing"
    limit 30 systemctl list-jobs --no-pager || true
    limit 30 systemctl --failed --no-pager || true
    ip addr || true
    limit 30 journalctl -b --no-pager | tail -n 100 || true
}
finish() {
    status=$?
    if [ "$status" -ne 0 ]; then
        say "FAILED ($status)"
        dump
    fi
}
trap finish EXIT

# The check may run as soon as the container starts: wait for PID 1, systemd, to take requests, then for the boot. A
# host without DHCP delays the boot by dhcpcd's 30 seconds at most; it must not stop it.
test "$(cat /proc/1/comm)" = systemd
say "waiting for systemd"
for _ in $(seq 1 120); do
    if [ -S /run/systemd/private ]; then break; fi
    sleep 1
done
# Into a file, not $(...): a child left behind by a timed-out systemctl would hold the pipe open, and the wait with it.
limit 150 systemctl is-system-running --wait > "$ci/state" 2>&1 || true
state=$(head -n 1 "$ci/state")
say "systemd: $state"
limit 30 systemctl --failed --no-pager || true
case $state in
running | degraded) ;;
*) exit 1 ;;
esac
ip -br addr || true

answers() {
    # $1: the port; a connection, then for the WebSocket port an HTTP status line in reply to an upgrade
    if [ "$1" = 8079 ]; then
        limit 5 bash -c 'exec 3<>/dev/tcp/127.0.0.1/8079 &&
            printf "%s\r\n" "GET / HTTP/1.1" "Host: 127.0.0.1" "Upgrade: websocket" "Connection: Upgrade" \
                "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==" "Sec-WebSocket-Version: 13" "" >&3 &&
            head -n 1 <&3 | grep -q "^HTTP/1.1 "'
    else
        limit 5 bash -c 'exec 3<>/dev/tcp/127.0.0.1/8078'
    fi
}

# Both ports answer within a minute (the server loads its world first), and the unit runs the server, as verity.
serving() {
    up=no
    for second in $(seq 1 60); do
        if answers 8078 2> /dev/null && answers 8079 2> /dev/null; then
            up=yes
            say "both ports answer after ${second} tries"
            break
        fi
        sleep 1
    done
    limit 30 systemctl status verity-server --no-pager || true
    limit 30 journalctl -u verity-server --no-pager | tail -n 40 || true
    ss -ltn || true
    test "$up" = yes
    test "$(systemctl is-active verity-server)" = active
    test "$(systemctl show -p User --value verity-server)" = verity
}

if [ "$mode" = --reboot ]; then
    # The world from the first boot is in /srv/eo: systemd started the server at boot, with no help.
    serving
    say "after the restart, systemd started verity-server at boot and it answers on 8078 and 8079"
    exit 0
fi

# /tmp must work for the server's user, a tmpfs or not.
findmnt /tmp || true
# shellcheck disable=SC2016 # the inner shell expands it
runuser -u verity -- sh -c 'f=$(mktemp) && rm "$f"'
say "/tmp is writable by verity"
test "$(systemctl is-enabled verity-server)" = enabled
# No game data yet: the unit is skipped at boot, not failed.
test "$(systemctl show -p ConditionResult --value verity-server)" = no
say "the unit is enabled and waits for /srv/eo/config/server.ini"

# A 0.0.28 world made from the fixtures by the container's own world tool (docs/MIGRATING_FROM_EOSERV.md, step 4).
limit 120 verity-worldtool import --source eoserv --from "$ci/eoserv" --base "$ci/base" --to "$ci/world" \
    --write-config --accept-loss
cp -R "$ci/world/." /srv/eo/
chown -R verity:verity /srv/eo
cd /srv/eo
runuser -u verity -- mkdir -p data logs
limit 60 runuser -u verity -- verity-dbtool init data/endless_db.sqlite
say "the world and the database are in /srv/eo; starting verity-server"
limit 60 systemctl start verity-server
serving
say "verity-server is active under systemd and answers on 8078 and 8079"

limit 60 systemctl stop verity-server
test "$(systemctl is-active verity-server || true)" = inactive
say "verity-server stopped"
