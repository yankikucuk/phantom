#pragma once

#include "engine/data/content.h"

#include "engine/data/settings.h"
#include "engine/sound/mixer.h"
#include "strategy/data/audioDefinitions.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The sound of a game: it decodes the sounds that audio.lua names while
 * the game loads, turns the events of every tick into sounds, plays the
 * interface's answers, keeps the music going and feeds the mixer's output
 * to the sound card. The simulation knows nothing of it, so sound never
 * changes the game.
 *
 * Shots, deaths and placed buildings are heard where they happen. The
 * answers of units and the announcements of finished production are
 * voices without a place, and only the local player hears the
 * announcements of its own production. Clicks and refusals belong to the
 * interface.
 *
 * When audio.lua describes battle music, the music follows the battle
 * around the local player (battleMusic.h), crossfading from level to
 * level, until a mission chooses its music, which then holds.
 */
typedef struct GameAudio GameAudio;

/* What the interface asks the audio to play. */
typedef enum AudioCue {
    AUDIO_CUE_CLICK,
    AUDIO_CUE_CANNOT,
    /* The answers of a unit of the given type when it is selected, moved or sent to attack. */
    AUDIO_CUE_SELECT,
    AUDIO_CUE_MOVE,
    AUDIO_CUE_ATTACK,
    /* The local player came under attack, which the interface signals on the minimap. */
    AUDIO_CUE_UNDER_ATTACK,
} AudioCue;

/*
 * Creates the audio of a game and decodes every sound of the definitions.
 * A sound is read from its path in the content folders, the last mod that
 * holds it or else the game folder, or, when that file
 * is missing, from the Opus file of the same name in the folder packed/
 * that the packaging tool fills. With a device, the sound card is opened,
 * and a game without one runs silently; without a device, which serves
 * headless runs and tests, the mixer still runs when gameAudioRender asks.
 * The first piece of music, or the first of the battle music's calmest
 * level, starts at once. It returns NULL and writes the reason into the
 * error buffer when a sound cannot be read.
 */
GameAudio* gameAudioCreate(const ContentFolders* content, const AudioDefinitions* definitions,
                           uint8_t localPlayer, bool withDevice, char* error, size_t errorCapacity);

/* Stops the sound, closes the device and frees every sound. */
void gameAudioDestroy(GameAudio* audio);

/*
 * Takes the volumes of the settings, each a percent of full volume. While
 * a stream hushes the music, the music keeps silent and takes its new
 * volume when the stream stops.
 */
void gameAudioSetVolumes(GameAudio* audio, const GameSettings* settings);

/*
 * Plays the sounds of the events of the tick that the snapshot describes,
 * leaving out what happened out of the local player's sight under the fog
 * of war; without a view, everything is heard. It also measures the battle
 * for the battle music.
 */
void gameAudioHandleTick(GameAudio* audio, const WorldSnapshot* snapshot,
                         const VisibilityView* visibility);

/* Plays what the interface asks for; the entity type matters only for a unit's answers. */
void gameAudioCue(GameAudio* audio, AudioCue cue, uint16_t entityType);

/*
 * Plays a sound file of the game folder at a place in the world, which
 * missions use for sounds of their own. The file is decoded the first
 * time it is played and kept afterwards. It returns false when it cannot
 * be read.
 */
bool gameAudioPlayFile(GameAudio* audio, const char* path, bool placed, float x, float y);

/*
 * Replaces the music with the piece of the name, or with the first piece
 * for an empty name, as a mission's playMusic asks. A piece chosen by name
 * holds from then on: the battle no longer changes the music. It returns
 * false when there is no such piece.
 */
bool gameAudioPlayMusic(GameAudio* audio, const char* name);

/* Returns the name of the piece of music that plays, or an empty text when none does. */
const char* gameAudioMusicName(const GameAudio* audio);

/*
 * Plays a stream, such as the sound of a video, in place of any earlier
 * one. A cut-scene brings its own music, so it may hush the game's music
 * until the stream stops.
 */
void gameAudioPlayStream(GameAudio* audio, MixerStream stream, bool hushMusic);

/* Stops the stream and lets the game's music be heard again. */
void gameAudioStopStream(GameAudio* audio);

/*
 * Hears the game as another player, as a replay does when it shows that
 * player's eyes: the player's own events are heard out of sight, and the
 * battle music follows the player's battles from the next tick on.
 */
void gameAudioSetLocalPlayer(GameAudio* audio, uint8_t localPlayer);

/* Moves the listener, so sounds are placed by the view. */
void gameAudioListen(GameAudio* audio, const Listener* listener);

/*
 * Keeps the sound card supplied: it mixes as many frames as it takes to
 * keep about sixty milliseconds queued. Without a device it does nothing.
 */
void gameAudioUpdate(GameAudio* audio);

/*
 * Mixes frames into the buffer, interleaved in the mixer's channels, which
 * are stereo without a device; tests and headless runs use it.
 */
void gameAudioRender(GameAudio* audio, float* frames, uint32_t frameCount);

/* Returns the mixer, which tests read. */
const Mixer* gameAudioMixer(const GameAudio* audio);
