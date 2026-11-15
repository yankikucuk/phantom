#!/usr/bin/env python3
"""Draws the test decals of the proving ground's highland terrain set.

The decals are painted from noise and simple shapes, so they raise no
licence questions, and written as RGBA PNG files with the standard library
alone. Each texture runs along the decal's length from left to right and
across its width from top to bottom; the renderer stretches it over the
rectangle that the terrain set gives the decal.

    tools/terrain/makeTestDecals.py [game folder]

writes road.png, crater.png and tracks.png into textures/decals of the game
folder, tests/game/data by default. The same run always gives the same bytes.
"""

import math
import pathlib
import struct
import sys
import zlib

SIZE = 128


def lattice(x: int, y: int, seed: int) -> float:
    """Returns a value from 0 to 1 that belongs to one corner of the noise lattice."""
    value = (x * 374761393 + y * 668265263 + seed * 2147483647) & 0xFFFFFFFF
    value = ((value ^ (value >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((value ^ (value >> 16)) & 0xFFFF) / 65535.0


def noise(x: float, y: float, seed: int) -> float:
    """Smooth value noise, which tiles every SIZE pixels at the scales used here."""
    left, bottom = math.floor(x), math.floor(y)
    fraction_x, fraction_y = x - left, y - bottom
    smooth_x = fraction_x * fraction_x * (3 - 2 * fraction_x)
    smooth_y = fraction_y * fraction_y * (3 - 2 * fraction_y)
    period = SIZE // 8

    def corner(dx: int, dy: int) -> float:
        return lattice((left + dx) % period, (bottom + dy) % period, seed)

    lower = corner(0, 0) + (corner(1, 0) - corner(0, 0)) * smooth_x
    upper = corner(0, 1) + (corner(1, 1) - corner(0, 1)) * smooth_x
    return lower + (upper - lower) * smooth_y


def grain(x: int, y: int, seed: int) -> float:
    """Two octaves of noise for the grain of earth, from 0 to 1."""
    return 0.65 * noise(x / 8.0, y / 8.0, seed) + 0.35 * noise(x / 4.0, y / 4.0, seed + 1)


def clamp(value: float) -> int:
    return max(0, min(255, int(round(value))))


def road(x: int, y: int) -> tuple:
    """A packed dirt road: full along its length, so pieces join, fading at its sides."""
    across = abs((y + 0.5) / SIZE - 0.5) * 2.0
    edge = 0.72 + 0.12 * (noise(x / 6.0, 3.0, 7) - 0.5)
    alpha = 1.0 if across < edge else max(0.0, 1.0 - (across - edge) / 0.2)
    shade = 0.8 + 0.4 * grain(x, y, 11)
    rut = 0.82 if abs(across - 0.45) < 0.08 else 1.0
    return (clamp(132 * shade * rut), clamp(108 * shade * rut), clamp(78 * shade * rut),
            clamp(255 * alpha))


def crater(x: int, y: int) -> tuple:
    """A shell crater: a dark scorched hollow inside a lighter rim of thrown earth."""
    distance = math.hypot((x + 0.5) / SIZE - 0.5, (y + 0.5) / SIZE - 0.5) * 2.0
    ragged = distance + 0.08 * (noise(x / 5.0, y / 5.0, 23) - 0.5)
    if ragged > 1.0:
        return (0, 0, 0, 0)
    shade = 0.8 + 0.4 * grain(x, y, 31)
    if ragged < 0.62:
        depth = 0.35 + 0.45 * ragged / 0.62
        return (clamp(70 * depth * shade), clamp(58 * depth * shade), clamp(46 * depth * shade),
                255)
    rim = 1.0 - abs(ragged - 0.75) / 0.25
    alpha = 1.0 if ragged < 0.85 else (1.0 - ragged) / 0.15
    light = 0.9 + 0.35 * max(0.0, rim)
    return (clamp(118 * light * shade), clamp(100 * light * shade), clamp(76 * light * shade),
            clamp(255 * alpha))


def tracks(x: int, y: int) -> tuple:
    """Two tracks of a vehicle with the marks of its treads, open ground between them."""
    across = (y + 0.5) / SIZE
    in_track = abs(across - 0.25) < 0.09 or abs(across - 0.75) < 0.09
    if not in_track:
        return (0, 0, 0, 0)
    tread = 0.75 if (x // 6) % 2 == 0 else 1.0
    shade = 0.85 + 0.3 * grain(x, y, 41)
    return (clamp(84 * tread * shade), clamp(70 * tread * shade), clamp(54 * tread * shade), 190)


def write_png(path: pathlib.Path, paint) -> None:
    """Writes an RGBA PNG of SIZE by SIZE pixels painted by the function."""
    rows = bytearray()
    for y in range(SIZE):
        rows.append(0)
        for x in range(SIZE):
            rows.extend(paint(x, y))

    def chunk(tag: bytes, data: bytes) -> bytes:
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 6, 0, 0, 0)
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
           chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))
    path.write_bytes(png)


def main() -> None:
    game = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "tests/game/data")
    folder = game / "textures" / "decals"
    folder.mkdir(parents=True, exist_ok=True)
    for name, paint in (("road", road), ("crater", crater), ("tracks", tracks)):
        write_png(folder / f"{name}.png", paint)
        print(f"makeTestDecals: wrote {folder / name}.png")


if __name__ == "__main__":
    main()
