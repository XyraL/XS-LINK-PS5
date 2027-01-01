#!/bin/sh
# Types commands into the server, starts it again, and looks at what it still knows.
#     tests/server.sh build/link-server
set -e
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
printf 'name=State\nadmin=the boss\njump=4\nvoice=everybody\nport=38759\n' > "$T/settings"
{ echo "jump 7"; echo "jump 700"; echo "nothing 1"; echo "clock 21:30"; echo "pvp off"; echo rules; echo help; sleep 1; echo quit; } | "$1" --settings "$T/settings" --state "$T/state" --local > "$T/first"
grep -q "^jump is 7 now" "$T/first" && grep -q "^That does not fit" "$T/first" && grep -q '^There is no "nothing 1"' "$T/first"
grep -q "^jump=7$" "$T/state" && grep -q "^clock=21:30$" "$T/state" && grep -q "^pvp=off$" "$T/state" && grep -q "^voice=everybody$" "$T/state"
printf 'ban=203.0.113.7\nfuture=1\n' >> "$T/state" # a line from a newer version does no harm
{ sleep 1; echo rules; echo forgive; sleep 1; echo quit; } | "$1" --settings "$T/settings" --state "$T/state" --local > "$T/second"
grep -q "^jump     7 " "$T/second" && grep -q "^1 can come back" "$T/second"
! grep -q "^ban=" "$T/state"
! "$1" --settings "$T/nothing" --local > /dev/null
echo "server ok"
