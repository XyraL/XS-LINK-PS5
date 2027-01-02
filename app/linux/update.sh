#!/bin/sh
# Updates a LINK server that runs already, from a copy of this project. Its settings, rules and bans stay. As root:
#     cd XS-LINK-PS5 && git pull && sh app/linux/update.sh
set -e
cd "$(dirname "$0")/../.."
if [ "$(id -u)" != 0 ]; then
    echo "Run it as root: sudo sh app/linux/update.sh"
    exit 1
fi
if [ ! -x /usr/local/bin/link-server ]; then
    echo "There is no LINK server here yet. Install it with install.sh first."
    exit 1
fi
if ! command -v cc > /dev/null; then
    echo "This server needs a compiler. Install it, then run this again: apt install -y gcc"
    exit 1
fi
NEW=$(mktemp)
trap 'rm -f "$NEW"' EXIT
cc -std=gnu11 -O2 -o "$NEW" link/*.c server/*.c
# The old one stays until the new one runs.
cp -p /usr/local/bin/link-server /usr/local/bin/link-server.old
systemctl stop link-server
install -m 755 "$NEW" /usr/local/bin/link-server
systemctl start link-server || true
sleep 2
if systemctl is-active --quiet link-server; then
    rm -f /usr/local/bin/link-server.old
    echo "The LINK server is updated and runs. Settings, rules and bans are the same."
else
    journalctl -u link-server -n 15 --no-pager
    mv /usr/local/bin/link-server.old /usr/local/bin/link-server
    systemctl restart link-server
    echo "The new one did not start. The old one is back."
    exit 1
fi
