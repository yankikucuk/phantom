/*
 * Packs the sounds of a small game folder as the packaging tool does. Every
 * FLAC and WAV master below the folder must become an Opus file in
 * packed/ that decodes to the same length, packed/ itself must never be
 * searched, a second run must encode nothing, and a changed master must be
 * encoded again. Once a master is gone, the audio must play its Opus file.
 */

#include "engine/pack/soundPacking.h"
#include "check.h"
#include "strategy/audio/gameAudio.h"
#include "testContent.h"

#include "testFiles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* const GAME = PHANTOM_TEST_OUTPUT "/packGame";

static bool exists(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file != NULL) {
        fclose(file);
    }
    return file != NULL;
}

static void pack(uint32_t encoded, uint32_t skipped) {
    SoundPackReport report;
    char error[512];
    bool packed = soundPackGame(GAME, &report, error, sizeof error);
    if (!packed) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(packed && report.encoded == encoded && report.skipped == skipped);
}

int main(void) {
    makeTestFolder(GAME);
    makeTestFolder(PHANTOM_TEST_OUTPUT "/packGame/assets");
    makeTestFolder(PHANTOM_TEST_OUTPUT "/packGame/assets/deep");
    remove(PHANTOM_TEST_OUTPUT "/packGame/packed/sounds.txt");
    copyTestFile(PHANTOM_FIXTURE_FOLDER "/sounds/tone.flac",
                 PHANTOM_TEST_OUTPUT "/packGame/assets/tone.flac");
    copyTestFile(PHANTOM_FIXTURE_FOLDER "/sounds/tone.flac",
                 PHANTOM_TEST_OUTPUT "/packGame/assets/deep/again.flac");
    pack(2, 0);
    pack(0, 2);
    const char* opusPath = PHANTOM_TEST_OUTPUT "/packGame/packed/assets/tone.opus";
    CHECK(exists(opusPath) &&
          exists(PHANTOM_TEST_OUTPUT "/packGame/packed/assets/deep/again.opus"));
    Sound sound;
    char error[SOUND_ERROR_CAPACITY];
    CHECK(soundLoad(opusPath, &sound, error, sizeof error));
    CHECK(sound.channels == 1 && sound.frameCount == 12000);
    soundRelease(&sound);

    /* A changed master is encoded again, and only that one. */
    FILE* changed = fopen(PHANTOM_TEST_OUTPUT "/packGame/assets/deep/again.flac", "ab");
    CHECK(changed != NULL);
    fputc(0, changed);
    fclose(changed);
    pack(1, 1);

    /* Without its master, the audio plays the packed file instead. */
    remove(PHANTOM_TEST_OUTPUT "/packGame/assets/tone.flac");
    AudioDefinitions* definitions = calloc(1, sizeof *definitions);
    CHECK(definitions != NULL);
    definitions->game[GAME_SOUND_CLICK].count = 1;
    strcpy(definitions->game[GAME_SOUND_CLICK].paths[0], "assets/tone.flac");
    GameAudio* audio =
        gameAudioCreate(testContent(GAME), definitions, 0, false, error, sizeof error);
    if (audio == NULL) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(audio != NULL);
    gameAudioCue(audio, AUDIO_CUE_CLICK, 0);
    CHECK(gameAudioMixer(audio)->voiceCount == 1);
    gameAudioDestroy(audio);
    free(definitions);
    return EXIT_SUCCESS;
}
