#!/bin/sh
# Runs app/linux/update.sh in a folder, with pretend system commands. Nothing of this computer is changed.
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/bin" "$T/usr/local/bin" "$T/project/app/linux"
cp -r "$HERE/link" "$HERE/server" "$T/project/"
sed "s#/usr/local/#$T/usr/local/#g" "$HERE/app/linux/update.sh" > "$T/project/app/linux/update.sh"
printf '#!/bin/sh\necho "$*" >> "%s/calls"\n[ "$1" = is-active ] && [ -e "%s/broken" ] && exit 3\nexit 0\n' "$T" "$T" > "$T/bin/systemctl"
printf '#!/bin/sh\necho "the log"\n' > "$T/bin/journalctl"
printf '#!/bin/sh\necho 0\n' > "$T/bin/id"
printf '#!/bin/sh\nexec %s "$@"\n' "${CC:-cc}" > "$T/bin/cc"
chmod +x "$T"/bin/*
export PATH="$T/bin:$PATH"
SERVER="$T/usr/local/bin/link-server"
# There is none yet
! sh "$T/project/app/linux/update.sh" > "$T/said"
grep -q "no LINK server here yet" "$T/said" && [ ! -e "$SERVER" ]
# The new one does not start, so the old one comes back
echo old > "$SERVER" && chmod 755 "$SERVER" && touch "$T/broken"
! sh "$T/project/app/linux/update.sh" > "$T/said"
grep -q "The old one is back" "$T/said" && [ "$(cat "$SERVER")" = old ]
# It starts
rm "$T/broken" "$T/calls"
sh "$T/project/app/linux/update.sh" > "$T/said"
grep -q "is updated and runs" "$T/said" && [ ! -e "$SERVER.old" ]
[ "$(tr '\n' ' ' < "$T/calls")" = "stop link-server start link-server is-active --quiet link-server " ]
{ sleep 1; echo quit; } | "$SERVER" --name "Night shift" --port 38759 --local | grep -q '"Night shift" runs at 127.0.0.1:38759'
echo "update.sh ok"
