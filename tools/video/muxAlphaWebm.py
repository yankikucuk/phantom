#!/usr/bin/env python3
"""Joins a colour WebM and an opacity WebM into one transparent WebM.

Usage: muxAlphaWebm.py colour.webm opacity.webm output.webm

Phantom plays transparent AV1 videos the way that WebM carries the alpha
of VP8 and VP9 (docs/decisions/tenthMilestoneVideo.md, item 7): the video
track sets AlphaMode to 1 and MaxBlockAdditionID to 1, and every picture is
a BlockGroup whose Block holds the colour picture and whose BlockAdditions
hold one BlockMore with the BlockAddID 1 and, as its BlockAdditional, the
picture of the same time from a second AV1 stream, whose brightness plane
is the opacity. No encoder writes this for AV1, so this tool does.

Both inputs are WebM files that ffmpeg wrote with the same frame rate,
the same number of pictures and key pictures at the same places, the
colour with its sound if it has any, the opacity with its pictures alone.
The output keeps the colour file's EBML header, segment information and
tracks, adds the two elements above to the video track, turns the video's
SimpleBlocks into BlockGroups (a predicted picture names the picture
before it in a ReferenceBlock), copies every other block unchanged in its
cluster, and writes a SeekHead and Cues for the key pictures, so the
engine can seek. Tags and other elements are left out.

Only the standard library of Python is used.
"""

import struct
import sys

EBML_HEADER = 0x1A45DFA3
SEGMENT = 0x18538067
SEEK_HEAD = 0x114D9B74
SEEK = 0x4DBB
SEEK_ID = 0x53AB
SEEK_POSITION = 0x53AC
INFO = 0x1549A966
TRACKS = 0x1654AE6B
TRACK_ENTRY = 0xAE
TRACK_NUMBER = 0xD7
TRACK_TYPE = 0x83
CODEC_ID = 0x86
MAX_BLOCK_ADDITION_ID = 0x55EE
VIDEO = 0xE0
ALPHA_MODE = 0x53C0
CLUSTER = 0x1F43B675
TIMESTAMP = 0xE7
SIMPLE_BLOCK = 0xA3
BLOCK_GROUP = 0xA0
BLOCK = 0xA1
BLOCK_ADDITIONS = 0x75A1
BLOCK_MORE = 0xA6
BLOCK_ADD_ID = 0xEE
BLOCK_ADDITIONAL = 0xA5
REFERENCE_BLOCK = 0xFB
CUES = 0x1C53BB6B
CUE_POINT = 0xBB
CUE_TIME = 0xB3
CUE_TRACK_POSITIONS = 0xB7
CUE_TRACK = 0xF7
CUE_CLUSTER_POSITION = 0xF1

# A SimpleBlock's flags: the picture is a key picture, and the lacing bits, which must be clear.
KEY_FLAG = 0x80
LACING_FLAGS = 0x06


def read_vint(data, offset, keep_marker):
    """Reads an EBML variable-length number and returns it with the offset after it."""
    first = data[offset]
    length = 1
    mask = 0x80
    while length <= 8 and not first & mask:
        length += 1
        mask >>= 1
    if length > 8:
        raise ValueError(f"bad variable-length number at {offset}")
    value = first if keep_marker else first & (mask - 1)
    for byte in data[offset + 1:offset + length]:
        value = value << 8 | byte
    if not keep_marker and value == (1 << (7 * length)) - 1:
        raise ValueError(f"an element of unknown size at {offset} is not supported")
    return value, offset + length


def elements(data, start=0, end=None):
    """Lists the elements between two offsets as (id, payload start, payload end)."""
    end = len(data) if end is None else end
    offset = start
    found = []
    while offset < end:
        element_id, offset = read_vint(data, offset, True)
        size, offset = read_vint(data, offset, False)
        found.append((element_id, offset, offset + size))
        offset += size
    return found


def child(data, parent, wanted):
    """Returns the first child of the wanted id of an element, or None."""
    for element in elements(data, parent[1], parent[2]):
        if element[0] == wanted:
            return element
    return None


def read_uint(data, element):
    return int.from_bytes(data[element[1]:element[2]], "big")


def encode_id(element_id):
    return element_id.to_bytes((element_id.bit_length() + 7) // 8, "big")


def encode_size(size):
    """Encodes a size in eight bytes, so a size never changes the length of what holds it."""
    return bytes([0x01]) + size.to_bytes(7, "big")


def element(element_id, payload):
    return encode_id(element_id) + encode_size(len(payload)) + payload


def unsigned(element_id, value, width=None):
    width = width or max(1, (value.bit_length() + 7) // 8)
    return element(element_id, value.to_bytes(width, "big"))


def segment_of(data):
    for found in elements(data):
        if found[0] == SEGMENT:
            return found
    raise ValueError("no Segment element")


def video_track(data, segment):
    """Returns the TrackEntry of the AV1 track and its track number."""
    tracks = child(data, segment, TRACKS)
    for entry in elements(data, tracks[1], tracks[2]):
        codec = child(data, entry, CODEC_ID)
        if entry[0] == TRACK_ENTRY and codec and data[codec[1]:codec[2]] == b"V_AV1":
            return entry, read_uint(data, child(data, entry, TRACK_NUMBER))
    raise ValueError("no AV1 track")


def parse_block(data, start, end):
    """Splits a SimpleBlock into its track, relative time, flags and picture."""
    track, offset = read_vint(data, start, False)
    relative = struct.unpack(">h", data[offset:offset + 2])[0]
    flags = data[offset + 2]
    if flags & LACING_FLAGS:
        raise ValueError("laced blocks are not supported")
    return track, relative, flags, data[offset + 3:end], offset - start


def video_pictures(data, segment, track_number):
    """Lists the video track's pictures in file order as (time, key, picture)."""
    pictures = []
    for cluster in elements(data, segment[1], segment[2]):
        if cluster[0] != CLUSTER:
            continue
        base = read_uint(data, child(data, cluster, TIMESTAMP))
        for block in elements(data, cluster[1], cluster[2]):
            if block[0] != SIMPLE_BLOCK:
                continue
            track, relative, flags, picture, _ = parse_block(data, block[1], block[2])
            if track == track_number:
                pictures.append((base + relative, bool(flags & KEY_FLAG), picture))
    return pictures


def transparent_tracks(data, segment, video_entry):
    """Writes the Tracks element again, with AlphaMode and MaxBlockAdditionID on the video."""
    tracks = child(data, segment, TRACKS)
    entries = b""
    for entry in elements(data, tracks[1], tracks[2]):
        if entry[:3] != video_entry[:3]:
            entries += element(entry[0], data[entry[1]:entry[2]])
            continue
        payload = b""
        for item in elements(data, entry[1], entry[2]):
            if item[0] == VIDEO:
                video = data[item[1]:item[2]] + unsigned(ALPHA_MODE, 1)
                payload += element(VIDEO, video)
            elif item[0] != MAX_BLOCK_ADDITION_ID:
                payload += element(item[0], data[item[1]:item[2]])
        payload += unsigned(MAX_BLOCK_ADDITION_ID, 1)
        entries += element(TRACK_ENTRY, payload)
    return element(TRACKS, entries)


def block_group(track_header, relative, picture, opacity, reference):
    """Builds the BlockGroup of one picture with its opacity as BlockAdditional 1."""
    block = track_header + struct.pack(">h", relative) + bytes([0]) + picture
    more = unsigned(BLOCK_ADD_ID, 1) + element(BLOCK_ADDITIONAL, opacity)
    payload = element(BLOCK, block) + element(BLOCK_ADDITIONS, element(BLOCK_MORE, more))
    if reference is not None:
        payload += element(REFERENCE_BLOCK, struct.pack(">h", reference))
    return element(BLOCK_GROUP, payload)


def transparent_clusters(data, segment, track_number, opacities):
    """Writes the clusters again and returns them with the key pictures' times and clusters."""
    clusters = []
    keys = []
    number = 0
    previous_time = None
    for cluster in elements(data, segment[1], segment[2]):
        if cluster[0] != CLUSTER:
            continue
        base = read_uint(data, child(data, cluster, TIMESTAMP))
        payload = b""
        for block in elements(data, cluster[1], cluster[2]):
            if block[0] != SIMPLE_BLOCK:
                payload += element(block[0], data[block[1]:block[2]])
                continue
            track, relative, flags, picture, header = parse_block(data, block[1], block[2])
            if track != track_number:
                payload += element(block[0], data[block[1]:block[2]])
                continue
            time = base + relative
            opacity_time, opacity_key, opacity = opacities[number]
            key = bool(flags & KEY_FLAG)
            if opacity_time != time or opacity_key != key:
                raise ValueError(f"picture {number}: the opacity's time or key picture differs")
            reference = None if key else previous_time - time
            if key:
                keys.append((time, len(clusters)))
            track_header = data[block[1]:block[1] + header]
            payload += block_group(track_header, relative, picture, opacity, reference)
            previous_time = time
            number += 1
        clusters.append(element(CLUSTER, payload))
    if number != len(opacities):
        raise ValueError(f"{number} pictures of colour but {len(opacities)} of opacity")
    return clusters, keys


def cues(keys, cluster_offsets, track_number):
    points = b""
    for time, cluster in keys:
        positions = unsigned(CUE_TRACK, track_number) + unsigned(
            CUE_CLUSTER_POSITION, cluster_offsets[cluster], 8)
        points += element(CUE_POINT, unsigned(CUE_TIME, time, 8) +
                          element(CUE_TRACK_POSITIONS, positions))
    return element(CUES, points)


def seek_head(positions):
    seeks = b""
    for element_id, position in positions:
        seeks += element(SEEK, element(SEEK_ID, encode_id(element_id)) +
                         unsigned(SEEK_POSITION, position, 8))
    return element(SEEK_HEAD, seeks)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__.split("\n\n")[1])
    colour = open(sys.argv[1], "rb").read()
    opacity_data = open(sys.argv[2], "rb").read()
    colour_segment = segment_of(colour)
    opacity_segment = segment_of(opacity_data)
    entry, track_number = video_track(colour, colour_segment)
    _, opacity_track = video_track(opacity_data, opacity_segment)
    opacities = video_pictures(opacity_data, opacity_segment, opacity_track)

    header = next(e for e in elements(colour) if e[0] == EBML_HEADER)
    info = child(colour, colour_segment, INFO)
    info_bytes = element(INFO, colour[info[1]:info[2]])
    tracks_bytes = transparent_tracks(colour, colour_segment, entry)
    clusters, keys = transparent_clusters(colour, colour_segment, track_number, opacities)

    # Every position has a fixed width, so the lengths are known before the positions.
    seek_length = len(seek_head([(INFO, 0), (TRACKS, 0), (CUES, 0)]))
    cues_length = len(cues(keys, [0] * len(clusters), track_number))
    info_at = seek_length
    tracks_at = info_at + len(info_bytes)
    cues_at = tracks_at + len(tracks_bytes)
    offsets = []
    position = cues_at + cues_length
    for cluster in clusters:
        offsets.append(position)
        position += len(cluster)
    body = (seek_head([(INFO, info_at), (TRACKS, tracks_at), (CUES, cues_at)]) + info_bytes +
            tracks_bytes + cues(keys, offsets, track_number) + b"".join(clusters))
    output = element(EBML_HEADER, colour[header[1]:header[2]]) + element(SEGMENT, body)
    with open(sys.argv[3], "wb") as file:
        file.write(output)
    print(f"muxAlphaWebm: {len(opacities)} pictures, {len(keys)} key pictures, "
          f"{len(output)} bytes")


if __name__ == "__main__":
    main()
