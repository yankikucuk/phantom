#include "strategy/audio/gameAudio.h"

#include "engine/platform/audioOutput.h"
#include "strategy/audio/battleMusic.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    /* A game decodes at most this many different sound files. */
    MAX_SOUNDS = 256,
    PATH_CAPACITY = 1024,
    /* The sound card is kept supplied with about sixty milliseconds of frames. */
    QUEUED_FRAMES = SOUND_RATE * 60 / 1000,
    /* Frames are mixed in blocks of ten milliseconds. */
    BLOCK_FRAMES = SOUND_RATE / 100,
    /* A new piece of music crossfades from the one before over this many seconds. */
    MUSIC_CROSSFADE_SECONDS = 2,
};

/*
 * The priorities of the kinds of sound: voices and the interface are
 * always heard, deaths before shots, because a battle has many more shots.
 */
enum {
    PRIORITY_SHOT = 1,
    PRIORITY_DEATH = 2,
    PRIORITY_VOICE = 3,
};

/* World positions are Q16.16 numbers; the audio works in world units as floats. */
static const float FIXED_SCALE = 1.0F / 65536.0F;

/* A decoded file, found again by its path inside the game folder. */
typedef struct LoadedSound {
    char path[AUDIO_PATH_CAPACITY];
    Sound sound;
} LoadedSound;

/* The decoded files of one sound, played in turn. */
typedef struct LoadedChoice {
    uint32_t count;
    uint32_t sounds[AUDIO_MAX_VARIANTS];
    uint32_t next;
} LoadedChoice;

struct GameAudio {
    /* The folders of the game and its mods, whose names outlive the audio. */
    ContentFolders content;
    uint8_t localPlayer;
    AudioDefinitions definitions;
    uint32_t soundCount;
    LoadedSound sounds[MAX_SOUNDS];
    LoadedChoice entities[DEFINITIONS_MAX_ENTITY_TYPES][ENTITY_SOUND_COUNT];
    LoadedChoice game[GAME_SOUND_COUNT];
    Mixer mixer;
    AudioOutput* output;
    /* The music's volume while a stream hushes it, or a negative number when none does. */
    float hushedMusicVolume;
    /* The number of the piece of music that plays, or -1. */
    int32_t playingPiece;
    /* Once a mission chooses its music, the battle no longer changes it. */
    bool missionChoseMusic;
    BattleMood battleMood;
    BattleWatch battleWatch;
};

static bool fileExists(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file != NULL) {
        fclose(file);
    }
    return file != NULL;
}

/*
 * Writes the full path of a sound: the master in the content folders, the
 * last that holds it, or, when none does, the Opus file in packed/ that a
 * released game or mod holds.
 */
static void resolvePath(const GameAudio* audio, const char* path, char* full) {
    contentPath(&audio->content, path, full, PATH_CAPACITY);
    if (fileExists(full)) {
        return;
    }
    char packed[PATH_CAPACITY];
    snprintf(packed, sizeof packed, "packed/%s", path);
    char* extension = strrchr(packed, '.');
    char* separator = strrchr(packed, '/');
    if (extension != NULL && (separator == NULL || extension > separator)) {
        *extension = '\0';
    }
    char opus[PATH_CAPACITY + 8];
    snprintf(opus, sizeof opus, "%s.opus", packed);
    contentPath(&audio->content, opus, full, PATH_CAPACITY);
}

/* Returns the number of the decoded file of the path, decoding it the first time, or -1. */
static int32_t loadSound(GameAudio* audio, const char* path, char* error, size_t errorCapacity) {
    for (uint32_t number = 0; number < audio->soundCount; number++) {
        if (strcmp(audio->sounds[number].path, path) == 0) {
            return (int32_t)number;
        }
    }
    if (audio->soundCount == MAX_SOUNDS) {
        snprintf(error, errorCapacity, "a game plays at most %d different sound files", MAX_SOUNDS);
        return -1;
    }
    LoadedSound* loaded = &audio->sounds[audio->soundCount];
    char full[PATH_CAPACITY];
    resolvePath(audio, path, full);
    if (!soundLoad(full, &loaded->sound, error, errorCapacity)) {
        return -1;
    }
    snprintf(loaded->path, sizeof loaded->path, "%s", path);
    return (int32_t)audio->soundCount++;
}

static bool loadChoice(GameAudio* audio, const SoundChoice* choice, LoadedChoice* loaded,
                       char* error, size_t errorCapacity) {
    *loaded = (LoadedChoice){.count = choice->count};
    for (uint32_t variant = 0; variant < choice->count; variant++) {
        int32_t sound = loadSound(audio, choice->paths[variant], error, errorCapacity);
        if (sound < 0) {
            return false;
        }
        loaded->sounds[variant] = (uint32_t)sound;
    }
    return true;
}

static bool loadEverything(GameAudio* audio, char* error, size_t errorCapacity) {
    const AudioDefinitions* definitions = &audio->definitions;
    for (uint32_t type = 0; type < DEFINITIONS_MAX_ENTITY_TYPES; type++) {
        for (uint32_t kind = 0; kind < ENTITY_SOUND_COUNT; kind++) {
            if (!loadChoice(audio, &definitions->entities[type][kind], &audio->entities[type][kind],
                            error, errorCapacity)) {
                return false;
            }
        }
    }
    for (uint32_t kind = 0; kind < GAME_SOUND_COUNT; kind++) {
        if (!loadChoice(audio, &definitions->game[kind], &audio->game[kind], error,
                        errorCapacity)) {
            return false;
        }
    }
    return true;
}

/*
 * Crossfades from the music that plays to the piece of the number. It
 * returns false, keeping the music, when the piece cannot be opened.
 */
static bool playPiece(GameAudio* audio, uint32_t piece) {
    char full[PATH_CAPACITY];
    resolvePath(audio, audio->definitions.music[piece].path, full);
    char error[SOUND_ERROR_CAPACITY];
    MusicStream* stream = musicStreamOpen(full, error, sizeof error);
    if (stream == NULL) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    /* A piece that takes over from another crossfades into it. */
    mixerFadeToMusic(&audio->mixer, stream, MUSIC_CROSSFADE_SECONDS * SOUND_RATE);
    audio->playingPiece = (int32_t)piece;
    return true;
}

GameAudio* gameAudioCreate(const ContentFolders* content, const AudioDefinitions* definitions,
                           uint8_t localPlayer, bool withDevice, char* error,
                           size_t errorCapacity) {
    GameAudio* audio = calloc(1, sizeof *audio);
    if (audio == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory for the audio");
        return NULL;
    }
    audio->content = *content;
    audio->localPlayer = localPlayer;
    audio->hushedMusicVolume = -1.0F;
    audio->definitions = *definitions;
    mixerCreate(&audio->mixer);
    if (!loadEverything(audio, error, errorCapacity)) {
        gameAudioDestroy(audio);
        return NULL;
    }
    audio->playingPiece = -1;
    battleMoodStart(&audio->battleMood);
    /* Battle music starts at its calmest level, other music with its first piece. */
    if (definitions->battle.levelCount > 0) {
        playPiece(audio, battleMoodNextPiece(&audio->battleMood, &definitions->battle));
    } else if (definitions->musicCount > 0) {
        playPiece(audio, 0);
    }
    if (withDevice) {
        /* The mixer renders the device's layout, and SDL fits it to the device. */
        mixerSetChannels(&audio->mixer, audioOutputDeviceChannels());
        audio->output = audioOutputOpen(SOUND_RATE, audio->mixer.channels);
    }
    return audio;
}

void gameAudioDestroy(GameAudio* audio) {
    if (audio == NULL) {
        return;
    }
    audioOutputClose(audio->output);
    mixerDestroy(&audio->mixer);
    for (uint32_t number = 0; number < audio->soundCount; number++) {
        soundRelease(&audio->sounds[number].sound);
    }
    free(audio);
}

/* The setting that gives each category of sound its volume, in the order of SoundCategory. */
static const SettingsVolume CATEGORY_VOLUMES[SOUND_CATEGORY_COUNT] = {
    SETTINGS_VOLUME_EFFECTS, SETTINGS_VOLUME_VOICE, SETTINGS_VOLUME_INTERFACE,
    SETTINGS_VOLUME_MUSIC, SETTINGS_VOLUME_VIDEO};

void gameAudioSetVolumes(GameAudio* audio, const GameSettings* settings) {
    for (uint32_t category = 0; category < SOUND_CATEGORY_COUNT; category++) {
        audio->mixer.volumes[category] =
            (float)settings->volumes[CATEGORY_VOLUMES[category]] / 100.0F;
    }
    audio->mixer.master = (float)settings->volumes[SETTINGS_VOLUME_MASTER] / 100.0F;
    /* While a stream hushes the music, the new volume waits until the stream stops. */
    if (audio->hushedMusicVolume >= 0.0F) {
        audio->hushedMusicVolume = audio->mixer.volumes[SOUND_MUSIC];
        audio->mixer.volumes[SOUND_MUSIC] = 0.0F;
    }
}

/* Plays the next file of a choice, if it has any. */
static void playChoice(GameAudio* audio, LoadedChoice* choice, SoundCategory category,
                       uint8_t priority, const WorldPosition* place) {
    if (choice->count == 0) {
        return;
    }
    SoundStart start = {
        .sound = &audio->sounds[choice->sounds[choice->next]].sound,
        .category = category,
        .priority = priority,
        .volume = 1.0F,
        .placed = place != NULL,
    };
    if (place != NULL) {
        start.x = (float)place->x * FIXED_SCALE;
        start.y = (float)place->y * FIXED_SCALE;
    }
    choice->next = (choice->next + 1) % choice->count;
    mixerPlay(&audio->mixer, &start);
}

static void playEvent(GameAudio* audio, const WorldEvent* event) {
    LoadedChoice* sounds = audio->entities[event->entityType];
    bool own = event->owner == audio->localPlayer;
    switch ((WorldEventKind)event->kind) {
    case WORLD_EVENT_SHOT:
        playChoice(audio, &sounds[ENTITY_SOUND_FIRE], SOUND_EFFECTS, PRIORITY_SHOT,
                   &event->position);
        break;
    case WORLD_EVENT_IMPACT:
        playChoice(audio, &sounds[ENTITY_SOUND_IMPACT], SOUND_EFFECTS, PRIORITY_SHOT,
                   &event->position);
        break;
    case WORLD_EVENT_REMOVED:
        /* A sold building leaves quietly; only what is destroyed makes a sound. */
        if (!event->sold) {
            playChoice(audio, &sounds[ENTITY_SOUND_DEATH], SOUND_EFFECTS, PRIORITY_DEATH,
                       &event->position);
        }
        break;
    case WORLD_EVENT_BUILDING_FINISHED:
        playChoice(audio, &audio->game[GAME_SOUND_BUILDING_PLACED], SOUND_EFFECTS, PRIORITY_DEATH,
                   &event->position);
        break;
    case WORLD_EVENT_UNIT_PRODUCED:
        if (own) {
            playChoice(audio, &audio->game[GAME_SOUND_UNIT_READY], SOUND_VOICE, PRIORITY_VOICE,
                       NULL);
        }
        break;
    case WORLD_EVENT_BUILDING_READY:
        if (own) {
            playChoice(audio, &audio->game[GAME_SOUND_BUILDING_READY], SOUND_VOICE, PRIORITY_VOICE,
                       NULL);
        }
        break;
    }
}

/*
 * Measures the battle of the tick and changes the music when it reaches
 * another level, unless a mission has chosen the music.
 */
static void followBattle(GameAudio* audio, const WorldSnapshot* snapshot,
                         const VisibilityView* visibility) {
    const BattleMusic* battle = &audio->definitions.battle;
    if (battle->levelCount == 0) {
        return;
    }
    BattleObservation observation = battleObserve(&audio->battleWatch, snapshot, visibility,
                                                  audio->localPlayer, battle->nearCells);
    if (battleMoodStep(&audio->battleMood, battle, observation) && !audio->missionChoseMusic) {
        playPiece(audio, battleMoodNextPiece(&audio->battleMood, battle));
    }
}

void gameAudioHandleTick(GameAudio* audio, const WorldSnapshot* snapshot,
                         const VisibilityView* visibility) {
    for (uint32_t number = 0; number < snapshot->eventCount; number++) {
        const WorldEvent* event = &snapshot->events[number];
        /* What happens out of the local player's sight is not heard, unless it is the player's own.
         */
        bool heard = event->owner == audio->localPlayer ||
                     visibilitySeenAt(visibility, event->position.x, event->position.y);
        if (event->entityType < DEFINITIONS_MAX_ENTITY_TYPES && heard) {
            playEvent(audio, event);
        }
    }
    followBattle(audio, snapshot, visibility);
}

void gameAudioCue(GameAudio* audio, AudioCue cue, uint16_t entityType) {
    if (entityType >= DEFINITIONS_MAX_ENTITY_TYPES) {
        return;
    }
    LoadedChoice* answers = audio->entities[entityType];
    switch (cue) {
    case AUDIO_CUE_CLICK:
        playChoice(audio, &audio->game[GAME_SOUND_CLICK], SOUND_INTERFACE, PRIORITY_VOICE, NULL);
        break;
    case AUDIO_CUE_CANNOT:
        playChoice(audio, &audio->game[GAME_SOUND_CANNOT], SOUND_INTERFACE, PRIORITY_VOICE, NULL);
        break;
    case AUDIO_CUE_SELECT:
        playChoice(audio, &answers[ENTITY_SOUND_SELECT], SOUND_VOICE, PRIORITY_VOICE, NULL);
        break;
    case AUDIO_CUE_MOVE:
        playChoice(audio, &answers[ENTITY_SOUND_MOVE], SOUND_VOICE, PRIORITY_VOICE, NULL);
        break;
    case AUDIO_CUE_ATTACK:
        playChoice(audio, &answers[ENTITY_SOUND_ATTACK], SOUND_VOICE, PRIORITY_VOICE, NULL);
        break;
    case AUDIO_CUE_UNDER_ATTACK:
        playChoice(audio, &audio->game[GAME_SOUND_UNDER_ATTACK], SOUND_INTERFACE, PRIORITY_VOICE,
                   NULL);
        break;
    }
}

bool gameAudioPlayFile(GameAudio* audio, const char* path, bool placed, float x, float y) {
    char error[SOUND_ERROR_CAPACITY];
    int32_t sound = loadSound(audio, path, error, sizeof error);
    if (sound < 0) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    SoundStart start = {
        .sound = &audio->sounds[sound].sound,
        .category = SOUND_EFFECTS,
        .priority = PRIORITY_VOICE,
        .volume = 1.0F,
        .placed = placed,
        .x = x,
        .y = y,
    };
    return mixerPlay(&audio->mixer, &start);
}

bool gameAudioPlayMusic(GameAudio* audio, const char* name) {
    const AudioDefinitions* definitions = &audio->definitions;
    for (uint32_t number = 0; number < definitions->musicCount; number++) {
        bool wanted =
            name[0] == '\0' ? number == 0 : strcmp(definitions->music[number].name, name) == 0;
        if (wanted) {
            audio->missionChoseMusic = name[0] != '\0';
            return playPiece(audio, number);
        }
    }
    return false;
}

const char* gameAudioMusicName(const GameAudio* audio) {
    return audio->playingPiece >= 0 ? audio->definitions.music[audio->playingPiece].name : "";
}

void gameAudioPlayStream(GameAudio* audio, MixerStream stream, bool hushMusic) {
    gameAudioStopStream(audio);
    if (hushMusic) {
        audio->hushedMusicVolume = audio->mixer.volumes[SOUND_MUSIC];
        audio->mixer.volumes[SOUND_MUSIC] = 0.0F;
    }
    mixerSetStream(&audio->mixer, stream);
}

void gameAudioStopStream(GameAudio* audio) {
    mixerSetStream(&audio->mixer, (MixerStream){0});
    if (audio->hushedMusicVolume >= 0.0F) {
        audio->mixer.volumes[SOUND_MUSIC] = audio->hushedMusicVolume;
        audio->hushedMusicVolume = -1.0F;
    }
}

void gameAudioSetLocalPlayer(GameAudio* audio, uint8_t localPlayer) {
    audio->localPlayer = localPlayer;
}

void gameAudioListen(GameAudio* audio, const Listener* listener) {
    audio->mixer.listener = *listener;
}

void gameAudioRender(GameAudio* audio, float* frames, uint32_t frameCount) {
    mixerRender(&audio->mixer, frames, frameCount);
}

void gameAudioUpdate(GameAudio* audio) {
    if (audio->output == NULL) {
        return;
    }
    float block[BLOCK_FRAMES * MIXER_MAX_CHANNELS];
    while (audioOutputQueuedFrames(audio->output) < QUEUED_FRAMES) {
        mixerRender(&audio->mixer, block, BLOCK_FRAMES);
        if (!audioOutputPush(audio->output, block, BLOCK_FRAMES)) {
            return;
        }
    }
}

const Mixer* gameAudioMixer(const GameAudio* audio) {
    return &audio->mixer;
}
