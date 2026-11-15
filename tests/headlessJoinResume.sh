#!/bin/sh
# Plays multiplayer games between separate processes of the engine over the
# loopback address, to prove joining and resuming outside one process. A
# computer opponent plays each side as its autopilot.
#
# 1. A host and a guest play, and the host asks every machine to save at
#    tick 300. The guest's process ends at tick 450; a new process joins
#    under the guest's name while the host waits for it, receives the game
#    as it stands, catches up and plays on. The host and the new process
#    must end at the same tick with the same state hash.
# 2. The host resumes the game it saved; a guest of the saved name takes
#    its slot, and both must again end alike.
#
# Neither run may report that the machines disagreed.
#
#   headlessJoinResume.sh <phantom> <game folder> <output folder> <port>

phantom="$1"
game="$2"
output="$3"
port="$4"
resumePort=$((port + 1))
saved="$output/joinResumeHost.phs"
rm -f "$saved"

# Runs one player in the background or the foreground and records its output.
player() {
    "$phantom" --headless --game "$game" --autopilot standard:normal "$@"
}

# Compares the final lines of two outputs and fails the test when they differ.
sameEnd() {
    first=$(grep '^tick' "$1")
    second=$(grep '^tick' "$2")
    if [ -z "$first" ] || [ "$first" != "$second" ]; then
        cat "$1" "$2"
        echo "$3: the machines ended in different states"
        exit 1
    fi
    if grep -q "disagreed" "$1" "$2"; then
        cat "$1" "$2"
        echo "$3: the relay found the machines to disagree"
        exit 1
    fi
}

# 1. Joining a running game.
player --host "$port" --name Host --ticks 900 --save-at 300 --save "$saved" \
    > "$output/joinHost.txt" 2>&1 &
host=$!
sleep 0.5
player --join "127.0.0.1:$port" --name Guest --ticks 450 \
    --save "$output/joinGuestSave.phs" > "$output/joinLeaving.txt" 2>&1
player --join "127.0.0.1:$port" --name Guest --ticks 900 \
    --save "$output/joinGuestSave.phs" > "$output/joinReturning.txt" 2>&1
returningStatus=$?
wait "$host"
hostStatus=$?
if [ "$hostStatus" -ne 0 ] || [ "$returningStatus" -ne 0 ]; then
    cat "$output/joinHost.txt" "$output/joinLeaving.txt" "$output/joinReturning.txt"
    echo "joining: a player did not finish the game"
    exit 1
fi
sameEnd "$output/joinHost.txt" "$output/joinReturning.txt" "joining"
if ! grep -q "joined the running game" "$output/joinReturning.txt"; then
    cat "$output/joinReturning.txt"
    echo "joining: the returning process did not join the running game"
    exit 1
fi
if [ ! -f "$saved" ]; then
    echo "joining: the host did not save the game"
    exit 1
fi

# 2. Resuming the saved game.
player --host "$resumePort" --name Host --load "$saved" --ticks 600 \
    > "$output/resumeHost.txt" 2>&1 &
host=$!
sleep 0.5
player --join "127.0.0.1:$resumePort" --name Guest --ticks 600 \
    --save "$output/resumeGuestSave.phs" > "$output/resumeGuest.txt" 2>&1
guestStatus=$?
wait "$host"
hostStatus=$?
if [ "$hostStatus" -ne 0 ] || [ "$guestStatus" -ne 0 ]; then
    cat "$output/resumeHost.txt" "$output/resumeGuest.txt"
    echo "resuming: a player did not finish the game"
    exit 1
fi
sameEnd "$output/resumeHost.txt" "$output/resumeGuest.txt" "resuming"
if ! grep -q "went on from a saved game" "$output/resumeHost.txt" "$output/resumeGuest.txt"; then
    cat "$output/resumeHost.txt" "$output/resumeGuest.txt"
    echo "resuming: the game did not go on from the saved one"
    exit 1
fi
cat "$output/joinHost.txt" "$output/resumeHost.txt"
