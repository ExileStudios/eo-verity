#!/bin/sh
# Makes CI's automated-install ISO of Proxmox VE 9 (.github/workflows/lxc.yml, job proxmox), in a debian:trixie
# container: proxmox-auto-install-assistant from Proxmox's own repository (its key checked by the SHA-256 Proxmox
# publishes), the answer file checked, then built into the ISO (--fetch-from iso).
#
#   sh pve-prepare-iso.sh SOURCE.iso ANSWER.toml OUT.iso
set -eu
iso=$1
answer=$2
out=$3
key=/usr/share/keyrings/proxmox-archive-keyring.gpg
key_sha256=136673be77aba35dcce385b28737689ad64fd785a797e57897589aed08db6e45

apt-get update
apt-get install -y --no-install-recommends ca-certificates curl
curl -fsSL -o "$key" https://enterprise.proxmox.com/debian/proxmox-archive-keyring-trixie.gpg
echo "$key_sha256  $key" | sha256sum -c -
printf '%s\n' 'Types: deb' 'URIs: http://download.proxmox.com/debian/pve' 'Suites: trixie' \
    'Components: pve-no-subscription' "Signed-By: $key" > /etc/apt/sources.list.d/proxmox.sources
apt-get update
apt-get install -y --no-install-recommends proxmox-auto-install-assistant xorriso
proxmox-auto-install-assistant validate-answer "$answer"
proxmox-auto-install-assistant prepare-iso "$iso" --fetch-from iso --answer-file "$answer" --output "$out"
ls -l "$out"
