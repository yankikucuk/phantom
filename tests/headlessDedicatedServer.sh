#!/bin/sh
# Plays a multiplayer game through a dedicated server: the test game's
# program runs as the server of the crossing, and two more processes join
# it, each with a computer opponent as its autopilot. Both players must end
# at the same tick with the same state hash, and the server must start the
# game, see both leave and report no disagreement.
#
#   headlessDedicatedServer.sh <program> <game folder> <output folder> <port>

program="$1"
game="$2"
output="$3"
port="$4"
serverOutput="$output/dedicatedServer.txt"
firstOutput="$output/dedicatedFirst.txt"
secondOutput="$output/dedicatedSecond.txt"

"$program" --game "$game" --server "$port" --map crossing --seed 9 > "$serverOutput" 2>&1 &
server=$!
sleep 0.5
"$program" --headless --game "$game" --join "127.0.0.1:$port" --name First \
    --autopilot standard:normal --ticks 900 > "$firstOutput" 2>&1 &
first=$!
"$program" --headless --game "$game" --join "127.0.0.1:$port" --name Second \
    --autopilot standard:hard --ticks 900 > "$secondOutput" 2>&1
secondStatus=$?
wait "$first"
firstStatus=$?
wait "$server"
serverStatus=$?

cat "$serverOutput" "$firstOutput" "$secondOutput"
if [ "$serverStatus" -ne 0 ] || [ "$firstStatus" -ne 0 ] || [ "$secondStatus" -ne 0 ]; then
    echo "a process did not finish"
    exit 1
fi
grep -q "server: the game started with 2 players" "$serverOutput" || { echo "no start"; exit 1; }
grep -q "server: every player left; 0 disagreements" "$serverOutput" || { echo "no clean end"; exit 1; }
firstHash=$(grep "^tick 900 hash" "$firstOutput")
secondHash=$(grep "^tick 900 hash" "$secondOutput")
if [ -z "$firstHash" ] || [ "$firstHash" != "$secondHash" ]; then
    echo "the players ended apart: '$firstHash' and '$secondHash'"
    exit 1
fi
echo "dedicated server game verified: $firstHash"
