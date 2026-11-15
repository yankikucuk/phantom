#!/bin/sh
# Makes the test videos of the proving ground: renders the frames of
# tools/video/renderTestVideo.py in Blender at 1080p and encodes them with
# the test music into WebM files with AV1 pictures and Opus sound, as
# docs/decisions/cinematicVideo.md decides:
#
#   tests/game/data/videos/tour.webm       1920 by 1080
#   tests/game/data/videos/tourSmall.webm  480 by 270, which the tests decode quickly
#
# Usage: tools/video/makeTestVideo.sh
#
# It needs Blender (set BLENDER to use another program) and an ffmpeg that
# has the encoders libsvtav1 and libopus. Rendering takes a few minutes.
set -eu

root="$(cd "$(dirname "$0")/../.." && pwd)"
blender="${BLENDER:-/Applications/Blender.app/Contents/MacOS/Blender}"
videos="$root/tests/game/data/videos"
frames="$(mktemp -d "${TMPDIR:-/tmp}/phantomVideoFrames.XXXXXX")"
trap 'rm -rf "$frames"' EXIT

"$blender" --background --factory-startup \
    --python "$root/tools/video/renderTestVideo.py" -- "$frames" 1920 1080 >/dev/null

mkdir -p "$videos"
music="$root/tests/game/data/assets/music/proving.flac"
# The music fades out over the last two of the video's eighteen seconds.
sound="-t 18 -af afade=t=out:st=16:d=2 -c:a libopus -b:a 128k"

ffmpeg -loglevel error -y -framerate 30 -i "$frames/frame%04d.png" -i "$music" \
    -map 0:v -map 1:a -c:v libsvtav1 -preset 6 -crf 36 -g 60 -pix_fmt yuv420p \
    $sound "$videos/tour.webm"
ffmpeg -loglevel error -y -framerate 30 -i "$frames/frame%04d.png" -i "$music" \
    -map 0:v -map 1:a -vf scale=480:270 -c:v libsvtav1 -preset 6 -crf 40 -g 60 \
    -pix_fmt yuv420p $sound "$videos/tourSmall.webm"
echo "wrote $videos/tour.webm and $videos/tourSmall.webm"
