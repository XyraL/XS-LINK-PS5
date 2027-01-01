#!/bin/sh
# Installs the LINK server on a Linux server, so that it starts by itself. Run it as root:
#     sh install.sh           installs or updates it
#     sh install.sh remove    takes it away again
set -e
cd "$(dirname "$0")"
if [ "$(id -u)" != 0 ]; then
    echo "Run it as root: sudo sh install.sh"
    exit 1
fi
if ! command -v systemctl > /dev/null; then
    echo "This system has no systemd. Start it by hand: ./link-server --settings settings"
    exit 1
fi
SERVICE=/etc/systemd/system/link-server.service
if [ "$1" = remove ]; then
    systemctl disable --now link-server 2> /dev/null || true
    rm -f "$SERVICE" /usr/local/bin/link-server
    rm -rf /etc/link-server /var/lib/link-server
    systemctl daemon-reload
    echo "The LINK server is removed."
    exit 0
fi
PROGRAM=link-server
if [ "$(uname -m)" != x86_64 ]; then # such as the ARM servers of some hosts
    if ! command -v cc > /dev/null; then
        echo "This server needs a compiler once. Install it, then run this again: apt install -y gcc"
        exit 1
    fi
    cc -std=gnu11 -O2 -o link-server.own src/link/*.c src/server/*.c
    PROGRAM=link-server.own
fi
systemctl stop link-server 2> /dev/null || true
install -m 755 "$PROGRAM" /usr/local/bin/link-server
id link-server > /dev/null 2>&1 || useradd --system --no-create-home --shell /usr/sbin/nologin link-server
install -d -m 750 -g link-server /etc/link-server
install -m 640 -g link-server settings /etc/link-server/settings
# The rules in the new settings count from now on. Bans stay.
STATE=/var/lib/link-server/state
if [ -f "$STATE" ]; then
    grep '^ban=' "$STATE" > /etc/link-server/bans || true
    cat /etc/link-server/bans > "$STATE"
    rm -f /etc/link-server/bans
fi
cat > "$SERVICE" << 'END'
[Unit]
Description=LINK server
After=network-online.target
Wants=network-online.target

[Service]
ExecStart=/usr/local/bin/link-server --settings /etc/link-server/settings --state /var/lib/link-server/state
StateDirectory=link-server
StateDirectoryMode=0750
User=link-server
Restart=always
RestartSec=3
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
RestrictAddressFamilies=AF_INET

[Install]
WantedBy=multi-user.target
END
PORT=$(sed -n 's/^port=//p' settings)
PORT=${PORT:-38600}
if command -v ufw > /dev/null && ufw status | grep -q "Status: active"; then
    ufw allow "$PORT/udp"
elif command -v firewall-cmd > /dev/null && firewall-cmd --state > /dev/null 2>&1; then
    firewall-cmd --permanent --add-port="$PORT/udp"
    firewall-cmd --reload
fi
systemctl daemon-reload
systemctl enable --now link-server
sleep 1
if systemctl is-active --quiet link-server; then
    echo "The LINK server runs, and starts by itself from now on."
    echo "If nobody can join, open UDP port $PORT on the website of your host too."
else
    journalctl -u link-server -n 15 --no-pager
    exit 1
fi
