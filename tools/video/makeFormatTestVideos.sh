#!/bin/sh
# Makes the small test videos of the formats beyond the tour's 8-bit
# opaque pictures, as docs/decisions/tenthMilestoneVideo.md describes:
#
#   tests/fixtures/videos/deepColor.webm    320 by 180, 10-bit pictures and a tone
#   tests/fixtures/videos/transparent.webm  320 by 180, pictures with an opacity
#
# Usage: tools/video/makeFormatTestVideos.sh
#
# Everything is synthesized by ffmpeg's lavfi sources, so the files raise
# no licence questions. It needs an ffmpeg with the encoders libsvtav1 and
# libopus, and python3. Both videos last two seconds at 30 pictures per
# second with a key picture every second, so the tests can seek.
#
# The 10-bit picture is drawn straight in yuv420p10le by geq: brightness
# rises across the picture from code 64 to 940 in steps that 8 bits cannot
# hold, and the colour differences move with time.
#
# The transparent video is two encodes: the colour from testsrc2, and the
# opacity as the brightness of a second 4:2:0 stream with neutral colour
# differences in the full range, a disc with a soft edge that moves over a
# clear background. muxAlphaWebm.py joins them as BlockAdditional 1.
set -eu

root="$(cd "$(dirname "$0")/../.." && pwd)"
videos="$root/tests/fixtures/videos"
work="$(mktemp -d "${TMPDIR:-/tmp}/phantomFormatVideos.XXXXXX")"
trap 'rm -rf "$work"' EXIT
mkdir -p "$videos"
# SVT-AV1 prints its configuration unless its own log level asks for errors alone.
export SVT_LOG=1

# The same encoder settings for every stream: a key picture every 30 pictures, closed groups
# and no key pictures at scene changes, so the colour and the opacity have them at the same
# pictures.
encoder="-c:v libsvtav1 -preset 8 -crf 30 -g 30 -svtav1-params scd=0:irefresh-type=2"
ffmpeg -loglevel error -y \
    -f lavfi -i "nullsrc=s=320x180:r=30:d=2,format=yuv420p10le,geq=lum='64+X*876/W':cb='512+200*sin(2*PI*T)+Y':cr='512+200*cos(2*PI*T)-Y'" \
    -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=2" \
    $encoder -pix_fmt yuv420p10le -c:a libopus -b:a 64k "$videos/deepColor.webm"

ffmpeg -loglevel error -y -f lavfi -i "testsrc2=s=320x180:r=30:d=2" \
    $encoder -pix_fmt yuv420p "$work/colour.webm"
ffmpeg -loglevel error -y \
    -f lavfi -i "nullsrc=s=320x180:r=30:d=2,format=yuv420p,geq=lum='255*clip((60-hypot(X-160-80*sin(PI*T),Y-90))/12,0,1)':cb=128:cr=128" \
    $encoder -pix_fmt yuv420p -color_range pc "$work/opacity.webm"
python3 "$root/tools/video/muxAlphaWebm.py" "$work/colour.webm" "$work/opacity.webm" \
    "$videos/transparent.webm"
echo "wrote $videos/deepColor.webm and $videos/transparent.webm"
