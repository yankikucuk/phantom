"""Synthesizes the test sounds and the test music of the proving ground.

The music is a calm loop and a shorter one for battles, which audio.lua's
battle music switches between.

The proving ground needs sounds that raise no licence questions, as the
owner decided for its test art, so every sound is made here from sine
waves, noise and simple envelopes. The script writes 16-bit WAV files into a
temporary folder with the standard library alone and turns them into the
FLAC masters of the game with the `flac` program, which audio.md names as
the format that sound designers deliver.

Usage: python3 tools/audio/makeTestSounds.py [game folder]

The game folder defaults to tests/game/data. The random numbers start from a
fixed seed, so the script always writes the same sounds.
"""

import math
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import wave

RATE = 48000
TWO_PI = 2.0 * math.pi


def silence(seconds):
    """Returns a list of zero samples lasting the given time."""
    return [0.0] * int(seconds * RATE)


def add(target, source, start=0.0, gain=1.0):
    """Adds the source into the target from the start time, growing the target if needed."""
    offset = int(start * RATE)
    if len(target) < offset + len(source):
        target.extend([0.0] * (offset + len(source) - len(target)))
    for index, value in enumerate(source):
        target[offset + index] += value * gain
    return target


def tone(frequency, seconds, end_frequency=None, attack=0.005, decay=None, shape="sine"):
    """A tone that may glide to another frequency, with a short attack and an exponential decay."""
    end_frequency = end_frequency or frequency
    count = int(seconds * RATE)
    samples = []
    phase = 0.0
    for index in range(count):
        share = index / count
        frequency_now = frequency + (end_frequency - frequency) * share
        phase += TWO_PI * frequency_now / RATE
        if shape == "triangle":
            value = 2.0 / math.pi * math.asin(math.sin(phase))
        else:
            value = math.sin(phase)
        time = index / RATE
        envelope = min(1.0, time / attack) if attack > 0 else 1.0
        if decay:
            envelope *= math.exp(-time / decay)
        else:
            envelope *= 1.0 - share
        samples.append(value * envelope)
    return samples


def noise(seconds, decay, smoothing, generator):
    """Noise with an exponential decay, smoothed by a one-pole low-pass filter; more smoothing is darker."""
    count = int(seconds * RATE)
    samples = []
    previous = 0.0
    for index in range(count):
        white = generator.uniform(-1.0, 1.0)
        previous += (white - previous) * (1.0 - smoothing)
        samples.append(previous * math.exp(-(index / RATE) / decay))
    return samples


def normalize(samples, peak):
    """Scales the samples so that the loudest one reaches the peak."""
    loudest = max(abs(value) for value in samples) or 1.0
    return [value * peak / loudest for value in samples]


def gunshot(generator, seconds, crack, body, smoothing):
    """A shot: a bright crack of noise over a short falling tone."""
    sound = noise(seconds, crack, smoothing, generator)
    add(sound, tone(body, seconds * 0.6, body * 0.5, attack=0.001, decay=crack * 1.5), gain=0.6)
    return normalize(sound, 0.8)


def explosion(generator, seconds, darkness, depth):
    """A blast: dark noise that dies away slowly over a deep falling tone."""
    sound = noise(seconds, seconds / 4.0, darkness, generator)
    add(sound, tone(depth, seconds * 0.8, depth * 0.4, attack=0.002, decay=seconds / 5.0), gain=0.8)
    return normalize(sound, 0.9)


def blips(frequencies, length=0.07, gap=0.03, shape="triangle"):
    """A short radio answer: a few quick notes in a row, as units acknowledge orders."""
    sound = []
    for number, frequency in enumerate(frequencies):
        add(sound, tone(frequency, length, attack=0.003, decay=length / 2.5, shape=shape), number * (length + gap))
    return normalize(sound, 0.6)


def chime(frequencies):
    """A soft chime of overlapping notes, which announces that something is ready."""
    sound = []
    for number, frequency in enumerate(frequencies):
        add(sound, tone(frequency, 0.6, attack=0.004, decay=0.18), number * 0.11)
    return normalize(sound, 0.6)


def effects(generator):
    """Returns the effects, voices and interface sounds by file name."""
    infantry_death = tone(520, 0.35, 180, attack=0.002, decay=0.12, shape="triangle")
    add(infantry_death, noise(0.2, 0.05, 0.5, generator), gain=0.3)
    placed = tone(90, 0.25, 60, attack=0.001, decay=0.06)
    add(placed, blips([660, 990], length=0.08, gap=0.02, shape="sine"), 0.08, 0.5)
    cannot = blips([150, 150], length=0.1, gap=0.05, shape="triangle")
    return {
        "rifleShot": gunshot(generator, 0.2, 0.03, 900, 0.35),
        "scoutGun": gunshot(generator, 0.15, 0.02, 1300, 0.2),
        "tankCannon": gunshot(generator, 0.7, 0.12, 140, 0.85),
        "outpostGun": gunshot(generator, 0.35, 0.06, 420, 0.6),
        "infantryDeath": normalize(infantry_death, 0.7),
        "vehicleExplosion": explosion(generator, 1.0, 0.9, 110),
        "buildingExplosion": explosion(generator, 1.8, 0.95, 70),
        "buildingPlaced": normalize(placed, 0.7),
        "click": normalize(tone(2400, 0.025, 1800, attack=0.0005, decay=0.006), 0.5),
        "cannot": cannot,
        "infantrySelect": blips([880, 1175]),
        "infantryMove": blips([1175, 880, 1175]),
        "infantryAttack": blips([1320, 1320, 1568]),
        "vehicleSelect": blips([440, 587], shape="sine"),
        "vehicleMove": blips([587, 440, 587], shape="sine"),
        "vehicleAttack": blips([660, 660, 784], shape="sine"),
        "unitReady": chime([784, 988, 1175]),
        "buildingReady": chime([523, 659, 784, 1047]),
    }


def music(generator):
    """A loop of 24 seconds: four chords at 80 beats per minute with a pad, a bass and drums.

    Each chord lasts two bars of four beats, and the loop ends exactly where
    it starts, so it repeats without a seam. The pad is spread a little
    between the channels, so the music sounds wide behind the effects.
    """
    beat = 60.0 / 80.0
    chords = [[220.0, 261.6, 329.6], [174.6, 220.0, 261.6], [130.8, 196.0, 261.6], [196.0, 246.9, 293.7]]
    length = int(len(chords) * 8 * beat * RATE)
    left = [0.0] * length
    right = [0.0] * length
    for number, chord in enumerate(chords):
        start = number * 8 * beat
        for voice, frequency in enumerate(chord):
            pad = tone(frequency, 8 * beat, attack=0.8, decay=6.0, shape="triangle")
            add(left, pad, start, 0.10 if voice % 2 == 0 else 0.07)
            add(right, pad, start, 0.07 if voice % 2 == 0 else 0.10)
        for step in range(8):
            bass = tone(chord[0] / 2.0, beat * 0.9, attack=0.01, decay=beat / 2.0)
            add(left, bass, start + step * beat, 0.22)
            add(right, bass, start + step * beat, 0.22)
            kick = tone(110, 0.25, 45, attack=0.001, decay=0.06)
            add(left, kick, start + step * beat, 0.35)
            add(right, kick, start + step * beat, 0.35)
            hat = noise(0.05, 0.012, 0.0, generator)
            add(left, hat, start + (step + 0.5) * beat, 0.08)
            add(right, hat, start + (step + 0.5) * beat, 0.06)
    del left[length:]
    del right[length:]
    loudest = max(max(abs(value) for value in left), max(abs(value) for value in right))
    scale = 0.7 / loudest
    return [value * scale for value in left], [value * scale for value in right]


def battle(generator):
    """A loop of 8 seconds for battles: two minor chords at 120 beats per minute, driven harder.

    The bass plays in eighths, the kick on every beat with a snare of noise
    on the second and fourth, and the loop ends where it starts, so the
    battle music of audio.lua repeats without a seam.
    """
    beat = 60.0 / 120.0
    chords = [[220.0, 261.6, 329.6], [196.0, 233.1, 293.7]]
    length = int(len(chords) * 8 * beat * RATE)
    left = [0.0] * length
    right = [0.0] * length
    for number, chord in enumerate(chords):
        start = number * 8 * beat
        for voice, frequency in enumerate(chord):
            pad = tone(frequency, 8 * beat, attack=0.05, decay=3.0, shape="triangle")
            add(left, pad, start, 0.08 if voice % 2 == 0 else 0.06)
            add(right, pad, start, 0.06 if voice % 2 == 0 else 0.08)
        for step in range(16):
            bass = tone(chord[0] / 2.0, beat * 0.45, attack=0.005, decay=beat / 4.0, shape="triangle")
            add(left, bass, start + step * beat / 2.0, 0.24)
            add(right, bass, start + step * beat / 2.0, 0.24)
        for step in range(8):
            kick = tone(120, 0.2, 40, attack=0.001, decay=0.05)
            add(left, kick, start + step * beat, 0.4)
            add(right, kick, start + step * beat, 0.4)
            if step % 2 == 1:
                snare = noise(0.15, 0.04, 0.3, generator)
                add(left, snare, start + step * beat, 0.18)
                add(right, snare, start + step * beat, 0.18)
    del left[length:]
    del right[length:]
    loudest = max(max(abs(value) for value in left), max(abs(value) for value in right))
    scale = 0.7 / loudest
    return [value * scale for value in left], [value * scale for value in right]


def write_wave(path, channels):
    """Writes 16-bit samples of one or two channels, interleaved, at 48 kHz."""
    with wave.open(path, "wb") as file:
        file.setnchannels(len(channels))
        file.setsampwidth(2)
        file.setframerate(RATE)
        frames = bytearray()
        for samples in zip(*channels):
            for value in samples:
                frames += struct.pack("<h", int(max(-1.0, min(1.0, value)) * 32767))
        file.writeframes(bytes(frames))


def write_flac(temporary, path, channels):
    """Writes the samples into a FLAC master through a temporary WAV file."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    wave_path = os.path.join(temporary, "sound.wav")
    write_wave(wave_path, channels)
    subprocess.run(["flac", "--silent", "--force", "--best", "-o", path, wave_path], check=True)


def main():
    game = sys.argv[1] if len(sys.argv) > 1 else "tests/game/data"
    if shutil.which("flac") is None:
        sys.exit("makeTestSounds: the flac program is needed, for example from Homebrew")
    generator = random.Random(2026)
    with tempfile.TemporaryDirectory() as temporary:
        for name, samples in effects(generator).items():
            write_flac(temporary, os.path.join(game, "assets", "sounds", name + ".flac"), [samples])
            print("wrote", name)
        left, right = music(generator)
        write_flac(temporary, os.path.join(game, "assets", "music", "proving.flac"), [left, right])
        print("wrote the music")
        left, right = battle(generator)
        write_flac(temporary, os.path.join(game, "assets", "music", "provingBattle.flac"), [left, right])
        print("wrote the battle music")


if __name__ == "__main__":
    main()
