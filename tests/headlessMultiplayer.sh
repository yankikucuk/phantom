#!/bin/sh
# Plays a headless multiplayer game between two processes of the engine
# over the loopback address: one hosts, one joins, and a computer opponent
# plays each side as its autopilot. Both must end at the same tick with the
# same state hash, and neither may report that the machines disagreed.
#
#   headlessMultiplayer.sh <phantom> <game folder> <output folder> <port>

phantom="$1"
game="$2"
output="$3"
port="$4"
hostOutput="$output/multiplayerHost.txt"
guestOutput="$output/multiplayerGuest.txt"

"$phantom" --headless --game "$game" --host "$port" --name Host \
    --autopilot standard:normal --ticks 900 > "$hostOutput" 2>&1 &
host=$!
sleep 0.5
"$phantom" --headless --game "$game" --join "127.0.0.1:$port" --name Guest \
    --autopilot standard:hard --ticks 900 > "$guestOutput" 2>&1
guestStatus=$?
wait "$host"
hostStatus=$?

cat "$hostOutput" "$guestOutput"
if [ "$hostStatus" -ne 0 ] || [ "$guestStatus" -ne 0 ]; then
    echo "a player did not finish the game"
    exit 1
fi
hostHash=$(grep '^tick' "$hostOutput")
guestHash=$(grep '^tick' "$guestOutput")
if [ -z "$hostHash" ] || [ "$hostHash" != "$guestHash" ]; then
    echo "the machines ended in different states"
    exit 1
fi
