#!/bin/sh
# Runs app/linux/install.sh in a folder, with pretend system commands. Nothing of this computer is changed.
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/bin" "$T/var/lib/link-server" "$T/etc/systemd/system" "$T/usr/local/bin" "$T/link-server/src"
for name in systemctl ufw useradd journalctl id uname; do
    printf '#!/bin/sh\necho "%s $*" >> "%s/calls"\n' "$name" "$T" > "$T/bin/$name"
done
echo '[ "$1" = -u ] && echo 0; [ "$1" = link-server ] && exit 1; exit 0' >> "$T/bin/id"
echo 'echo "Status: active"' >> "$T/bin/ufw"
echo "echo \${MACHINE:-x86_64}" >> "$T/bin/uname"
printf '#!/bin/sh\nexec %s "$@"\n' "${CC:-cc}" > "$T/bin/cc"
chmod +x "$T"/bin/*
cp -r "$HERE/link" "$HERE/server" "$T/link-server/src/"
cp "$1" "$T/link-server/link-server"
printf 'name=Night shift\npassword=pass word=1\nadmin=the boss\nplayers=32\npvp=on\njump=4\nport=38758\n' > "$T/link-server/settings"
printf 'pvp=off\njump=9\nban=203.0.113.7\n' > "$T/var/lib/link-server/state"
sed -e "s#/etc/#$T/etc/#g" -e "s#/usr/local/#$T/usr/local/#g" -e "s#/var/lib/#$T/var/lib/#g" -e 's# -g link-server##' "$HERE/app/linux/install.sh" > "$T/link-server/install.sh"
export PATH="$T/bin:$PATH"
for MACHINE in x86_64 aarch64; do
    export MACHINE
    sh "$T/link-server/install.sh" > "$T/said"
    grep -q "starts by itself from now on" "$T/said"
    grep -q "^ExecStart=.*/link-server --settings .*/etc/link-server/settings --state .*/var/lib/link-server/state$" "$T/etc/systemd/system/link-server.service"
    { sleep 1; echo quit; } | "$T/usr/local/bin/link-server" --settings "$T/etc/link-server/settings" --local | grep -q '"Night shift" runs at 127.0.0.1:38758'
    [ "$(cat "$T/var/lib/link-server/state")" = ban=203.0.113.7 ]
done
grep -q "^useradd --system" "$T/calls" && grep -q "^ufw allow 38758/udp" "$T/calls" && grep -q "^systemctl enable --now link-server" "$T/calls"
sh "$T/link-server/install.sh" remove | grep -q removed
[ ! -e "$T/etc/link-server" ] && [ ! -e "$T/var/lib/link-server" ] && [ ! -e "$T/usr/local/bin/link-server" ] && [ ! -e "$T/etc/systemd/system/link-server.service" ]
echo "install.sh ok"
