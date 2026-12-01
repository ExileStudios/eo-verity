#!/bin/sh
# The answer file of CI's unattended Proxmox VE 9 install (.github/workflows/lxc.yml, job proxmox), on stdout:
#
#   sh pve-answer.sh ROOT_PASSWORD "SSH_PUBLIC_KEY" > answer.toml
#
# Proxmox VE's automated installer (proxmox-auto-install-assistant): one virtio disk, ext4 (so that local-lvm takes
# the containers), the address from QEMU's DHCP. The password and the key are the job's own, made for this one run.
set -eu
password=$1
key=$2
cat <<EOF
[global]
keyboard = "en-us"
country = "us"
fqdn = "pve.ci.invalid"
mailto = "root@pve.ci.invalid"
timezone = "UTC"
root-password = "$password"
root-ssh-keys = ["$key"]
reboot-on-error = false

[network]
source = "from-dhcp"

[disk-setup]
filesystem = "ext4"
disk-list = ["vda"]
EOF
