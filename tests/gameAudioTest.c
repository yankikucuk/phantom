/*
 * Plays the sound of the proving ground without a sound card. Every file
 * that its audio.lua names must decode, the music must start at once, and
 * the scripted battle of the test map must make the shots, deaths and
 * placements heard as they happen and switch the music to the battle
 * level of audio.lua's battle music, unless a mission chose the music,
 * which must then hold. The volumes of the settings must reach
 * the mixer, the interface's cues must play the answers of units, and
 * malformed audio.lua and settings.lua files must be refused with a reason.
 */

#include "strategy/audio/gameAudio.h"
#include "check.h"
#include "scriptedGame.h"
#include "testContent.h"
#include "testFiles.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    /* One tick of the test game lasts this many frames at 48 kHz. */
    FRAMES_PER_TICK = SOUND_RATE / 30,
    BATTLE_TICKS = 900,
};

static double secondsNow(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static float peakOf(const float* frames, uint32_t count) {
    float peak = 0.0F;
    for (uint32_t sample = 0; sample < count; sample++) {
        peak = fmaxf(peak, fabsf(frames[sample]));
    }
    return peak;
}

static GameAudio* createProvingAudio(const GameDefinitions* definitions) {
    AudioDefinitions* audioDefinitions = malloc(sizeof *audioDefinitions);
    CHECK(audioDefinitions != NULL);
    char error[256];
    bool loaded = audioDefinitionsLoad(testContent(PHANTOM_GAME_FOLDER), definitions,
                                       audioDefinitions, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded && audioDefinitions->musicCount == 2 && audioDefinitions->battle.levelCount == 2);
    GameAudio* audio = gameAudioCreate(testContent(PHANTOM_GAME_FOLDER), audioDefinitions, 0, false,
                                       error, sizeof error);
    if (audio == NULL) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(audio != NULL);
    free(audioDefinitions);
    return audio;
}

/*
 * Plays the scripted battle and listens: shots and deaths must start
 * sounds in the mixer, and the battle must bring the battle music, while a
 * second audio, whose mission chose the calm piece, keeps it.
 */
static void testBattle(Match* match, GameAudio* audio, GameAudio* missionAudio,
                       WorldSnapshot* snapshot) {
    float frames[FRAMES_PER_TICK * MIXER_CHANNELS];
    gameAudioRender(audio, frames, FRAMES_PER_TICK);
    CHECK(peakOf(frames, FRAMES_PER_TICK * MIXER_CHANNELS) > 0.0F);
    CHECK(gameAudioMixer(audio)->music != NULL);
    CHECK(strcmp(gameAudioMusicName(audio), "proving") == 0);
    CHECK(gameAudioPlayMusic(missionAudio, "proving"));
    uint32_t battleTick = 0;
    uint32_t busiest = 0;
    uint32_t shots = 0;
    Listener listener = {.x = 24.0F, .y = 16.0F, .reach = 30.0F};
    gameAudioListen(audio, &listener);
    uint32_t sequence = 0;
    double mixing = 0.0;
    while (match->world.tick < BATTLE_TICKS) {
        queueScriptedOrders(match, &sequence);
        matchStep(match);
        worldPublish(&match->world, snapshot);
        for (uint32_t number = 0; number < snapshot->eventCount; number++) {
            shots += snapshot->events[number].kind == WORLD_EVENT_SHOT;
        }
        gameAudioHandleTick(audio, snapshot, NULL);
        gameAudioHandleTick(missionAudio, snapshot, NULL);
        if (battleTick == 0 && strcmp(gameAudioMusicName(audio), "provingBattle") == 0) {
            battleTick = snapshot->tick;
            /* The battle music crossfades in from the calm piece. */
            CHECK(gameAudioMixer(audio)->fadingMusic != NULL);
        }
        uint32_t playing = gameAudioMixer(audio)->voiceCount;
        busiest = playing > busiest ? playing : busiest;
        double start = secondsNow();
        gameAudioRender(audio, frames, FRAMES_PER_TICK);
        mixing += secondsNow() - start;
    }
    printf("shots %u, most sounds playing at once %u, mixing %.2f ms per second of sound\n", shots,
           busiest, 1000.0 * mixing / ((double)BATTLE_TICKS / 30.0));
    CHECK(shots > 0 && busiest >= 3);
    printf("the battle music started on tick %u\n", battleTick);
    CHECK(battleTick > 0 && strcmp(gameAudioMusicName(audio), "provingBattle") == 0);
    CHECK(strcmp(gameAudioMusicName(missionAudio), "proving") == 0);
}

static void testVolumesAndCues(GameAudio* audio, const GameDefinitions* definitions) {
    GameSettings settings = settingsDefaults();
    for (uint32_t volume = 0; volume < SETTINGS_VOLUME_COUNT; volume++) {
        settings.volumes[volume] = 0;
    }
    gameAudioSetVolumes(audio, &settings);
    float frames[FRAMES_PER_TICK * MIXER_CHANNELS];
    gameAudioRender(audio, frames, FRAMES_PER_TICK);
    CHECK(peakOf(frames, FRAMES_PER_TICK * MIXER_CHANNELS) == 0.0F);
    settings.volumes[SETTINGS_VOLUME_MASTER] = 100;
    settings.volumes[SETTINGS_VOLUME_VOICE] = 50;
    gameAudioSetVolumes(audio, &settings);
    const Mixer* mixer = gameAudioMixer(audio);
    CHECK(mixer->master == 1.0F && mixer->volumes[SOUND_VOICE] == 0.5F);
    CHECK(mixer->volumes[SOUND_MUSIC] == 0.0F);
    settings.volumes[SETTINGS_VOLUME_VIDEO] = 25;
    gameAudioSetVolumes(audio, &settings);
    CHECK(mixer->volumes[SOUND_VIDEO] == 0.25F);

    /* A building has no answers, so selecting it plays nothing. */
    uint32_t before = mixer->voiceCount;
    gameAudioCue(audio, AUDIO_CUE_SELECT,
                 (uint16_t)definitionsFindEntityType(definitions, "outpost"));
    CHECK(mixer->voiceCount == before);
    for (uint32_t type = 0; type < DEFINITIONS_MAX_ENTITY_TYPES; type++) {
        gameAudioCue(audio, AUDIO_CUE_MOVE, (uint16_t)type);
    }
    gameAudioCue(audio, AUDIO_CUE_CLICK, 0);
    CHECK(mixer->voiceCount > before);
    gameAudioRender(audio, frames, FRAMES_PER_TICK);
    CHECK(peakOf(frames, FRAMES_PER_TICK * MIXER_CHANNELS) > 0.0F);
    CHECK(!gameAudioPlayMusic(audio, "missing"));
    CHECK(gameAudioPlayMusic(audio, "proving"));
    CHECK(gameAudioPlayFile(audio, "assets/sounds/click.flac", true, 3.0F, 4.0F));
    CHECK(!gameAudioPlayFile(audio, "assets/sounds/missing.flac", false, 0.0F, 0.0F));
}

/*
 * A cut-scene's stream hushes the music, and the settings may change while
 * it plays, as the game menu opens over a cut-scene: the music must stay
 * hushed and take the new volume when the stream stops.
 */
static void testHushedVolumes(GameAudio* audio) {
    GameSettings settings = settingsDefaults();
    settings.volumes[SETTINGS_VOLUME_MUSIC] = 80;
    gameAudioSetVolumes(audio, &settings);
    const Mixer* mixer = gameAudioMixer(audio);
    gameAudioPlayStream(audio, (MixerStream){0}, true);
    CHECK(mixer->volumes[SOUND_MUSIC] == 0.0F);
    settings.volumes[SETTINGS_VOLUME_MUSIC] = 40;
    gameAudioSetVolumes(audio, &settings);
    CHECK(mixer->volumes[SOUND_MUSIC] == 0.0F);
    gameAudioStopStream(audio);
    CHECK(mixer->volumes[SOUND_MUSIC] == 0.4F);
    /* A stream that does not hush leaves the music as the settings have it. */
    gameAudioPlayStream(audio, (MixerStream){0}, false);
    settings.volumes[SETTINGS_VOLUME_MUSIC] = 20;
    gameAudioSetVolumes(audio, &settings);
    CHECK(mixer->volumes[SOUND_MUSIC] == 0.2F);
    gameAudioStopStream(audio);
    CHECK(mixer->volumes[SOUND_MUSIC] == 0.2F);
}

/*
 * A shot of the second player out of sight is not heard by the first, and
 * is heard once the audio hears the game as the second player, as a
 * replay that changes its viewer asks.
 */
static void testLocalPlayer(GameAudio* audio, const GameDefinitions* definitions) {
    static WorldSnapshot snapshot;
    snapshot = (WorldSnapshot){.tick = 1, .eventCount = 1};
    snapshot.events[0] = (WorldEvent){
        .kind = WORLD_EVENT_SHOT,
        .entityType = (uint16_t)definitionsFindEntityType(definitions, "rifleman"),
        .owner = 1,
        .position = {4 * FIXED_ONE, 4 * FIXED_ONE, 0},
    };
    uint8_t cells[64 * 64] = {0};
    VisibilityView unseen = {cells, 64, 64};
    const Mixer* mixer = gameAudioMixer(audio);
    uint32_t before = mixer->voiceCount;
    gameAudioHandleTick(audio, &snapshot, &unseen);
    CHECK(mixer->voiceCount == before);
    gameAudioSetLocalPlayer(audio, 1);
    snapshot.tick = 2;
    gameAudioHandleTick(audio, &snapshot, &unseen);
    CHECK(mixer->voiceCount == before + 1);
    gameAudioSetLocalPlayer(audio, 0);
}

static void writeText(const char* path, const char* text) {
    FILE* file = fopen(path, "wb");
    CHECK(file != NULL);
    fputs(text, file);
    fclose(file);
}

/* An audio.lua in a scratch game folder must be refused with the given reason. */
static void expectAudioRefusal(const GameDefinitions* definitions, const char* text,
                               const char* reason) {
    const char* folder = PHANTOM_TEST_OUTPUT "/audioGame";
    makeTestFolder(folder);
    writeText(PHANTOM_TEST_OUTPUT "/audioGame/audio.lua", text);
    AudioDefinitions* audio = malloc(sizeof *audio);
    CHECK(audio != NULL);
    char error[256];
    bool loaded =
        audioDefinitionsLoad(testContent(folder), definitions, audio, error, sizeof error);
    if (loaded || strstr(error, reason) == NULL) {
        fprintf(stderr, "expected \"%s\", got \"%s\"\n", reason, loaded ? "success" : error);
    }
    CHECK(!loaded && strstr(error, reason) != NULL);
    free(audio);
}

static void testRefusals(const GameDefinitions* definitions) {
    expectAudioRefusal(definitions, "audio = { types = { dragon = { fire = 'a.flac' } } }",
                       "no entity type");
    expectAudioRefusal(definitions, "audio = { types = { tank = { roar = 'a.flac' } } }",
                       "not a sound the engine knows");
    expectAudioRefusal(definitions, "audio = { game = { click = '../click.flac' } }",
                       "inside the game folder");
    expectAudioRefusal(definitions, "audio = { game = { click = { 'a', 'b', 'c', 'd', 'e' } } }",
                       "from 1 to 4 paths");
    expectAudioRefusal(definitions, "audio = { music = { { name = 'x' } } }", "file");

    const char* pieces = "audio = { music = { { name = 'calm', file = 'c.flac' }, "
                         "{ name = 'war', file = 'w.flac' } }, ";
    char text[512];
    snprintf(text, sizeof text,
             "%s battleMusic = { levels = { { music = { 'calm' } }, "
             "{ music = { 'storm' }, enter = 10 } } } }",
             pieces);
    expectAudioRefusal(definitions, text, "must name pieces of audio.music");
    snprintf(text, sizeof text,
             "%s battleMusic = { levels = { { music = { 'calm' }, enter = 5 }, "
             "{ music = { 'war' }, enter = 10 } } } }",
             pieces);
    expectAudioRefusal(definitions, text, "calmest level and has no enter");
    snprintf(text, sizeof text, "%s battleMusic = { levels = { { music = { 'calm' } } } } }",
             pieces);
    expectAudioRefusal(definitions, text, "from 2 to 4 levels");
    snprintf(text, sizeof text,
             "%s battleMusic = { levels = { { music = { 'calm' } }, "
             "{ music = { 'war' }, enter = 10, leave = 20 } } } }",
             pieces);
    expectAudioRefusal(definitions, text, "leave may not be greater than enter");
    snprintf(text, sizeof text,
             "%s battleMusic = { levels = { { music = { 'calm' } }, "
             "{ music = { 'war' }, enter = 10 }, { music = { 'war' }, enter = 10 } } } }",
             pieces);
    expectAudioRefusal(definitions, text, "greater than the calmer level's");
    snprintf(text, sizeof text,
             "%s battleMusic = { halfLife = -2, levels = { { music = { 'calm' } }, "
             "{ music = { 'war' }, enter = 10 } } } }",
             pieces);
    expectAudioRefusal(definitions, text, "halfLife must be a positive number");

    const char* folder = PHANTOM_TEST_OUTPUT "/";
    remove(PHANTOM_TEST_OUTPUT "/settings.lua");
    GameSettings settings;
    char error[256];
    CHECK(settingsLoad(folder, &settings, error, sizeof error));
    CHECK(settings.volumes[SETTINGS_VOLUME_MASTER] == 80);
    writeText(PHANTOM_TEST_OUTPUT "/settings.lua", "settings = { volume = { music = 25 } }");
    CHECK(settingsLoad(folder, &settings, error, sizeof error));
    CHECK(settings.volumes[SETTINGS_VOLUME_MUSIC] == 25 &&
          settings.volumes[SETTINGS_VOLUME_EFFECTS] == 100);
    /* A file from before the volume of videos keeps its default, and a newer one sets it. */
    CHECK(settings.volumes[SETTINGS_VOLUME_VIDEO] == 100);
    writeText(PHANTOM_TEST_OUTPUT "/settings.lua", "settings = { volume = { video = 40 } }");
    CHECK(settingsLoad(folder, &settings, error, sizeof error));
    CHECK(settings.volumes[SETTINGS_VOLUME_VIDEO] == 40);
    writeText(PHANTOM_TEST_OUTPUT "/settings.lua", "settings = { volume = { music = 250 } }");
    CHECK(!settingsLoad(folder, &settings, error, sizeof error));
    CHECK(settings.volumes[SETTINGS_VOLUME_MUSIC] == 60);

    /* The bound keys go into the file and come back, and a malformed binding is refused. */
    CHECK(settingsBind(&settings, "attackMove", "Q") && settingsBind(&settings, "skip", "Enter"));
    CHECK(settingsBind(&settings, "attackMove", "W") && settings.bindingCount == 2);
    CHECK(settingsWrite(folder, &settings));
    GameSettings reread;
    CHECK(settingsLoad(folder, &reread, error, sizeof error));
    CHECK(reread.bindingCount == 2 && strcmp(settingsBinding(&reread, "attackMove"), "W") == 0);
    CHECK(strcmp(settingsBinding(&reread, "skip"), "Enter") == 0);
    CHECK(settingsBinding(&reread, "gameMenu") == NULL);
    writeText(PHANTOM_TEST_OUTPUT "/settings.lua", "settings = { keys = { { action = 1 } } }");
    CHECK(!settingsLoad(folder, &reread, error, sizeof error) && reread.bindingCount == 0);
}

int main(void) {
    Match* match = calloc(1, sizeof *match);
    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    CHECK(match != NULL && snapshot != NULL);
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 7, .opponentCount = 2};
    settings.opponents[0] = (MatchOpponent){0, "standard", OPPONENT_HARD};
    settings.opponents[1] = (MatchOpponent){1, "standard", OPPONENT_HARD};
    CHECK(matchStart(match, &settings));
    GameAudio* audio = createProvingAudio(&match->definitions);
    GameAudio* missionAudio = createProvingAudio(&match->definitions);
    testBattle(match, audio, missionAudio, snapshot);
    gameAudioDestroy(missionAudio);
    testVolumesAndCues(audio, &match->definitions);
    testHushedVolumes(audio);
    testLocalPlayer(audio, &match->definitions);
    testRefusals(&match->definitions);
    gameAudioDestroy(audio);
    matchEnd(match);
    free(snapshot);
    free(match);
    return EXIT_SUCCESS;
}
