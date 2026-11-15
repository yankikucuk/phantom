#include "strategy/application/application.h"

/*
 * The application of a strategy game, as application.h describes. It reads the settings from the
 * command line and starts a match, on a map or as a mission, which it then either shows in a window
 * with the interface of the local player, or runs headless and reports its final state hash and the
 * mission's outcome. Both ways can record a replay or play one back and continue a saved game, and
 * a headless run can also draw its last tick into a PNG file and save the game it ends with. In the
 * window, F5 saves the game quickly, F9 loads the quick save, and the game saves itself every five
 * minutes of play into the last of three autosaves, all in the player's folder for the game.
 * Computer opponents can play any player of the map, the local player's included, which lets two
 * opponents play each other headless.
 *
 * A multiplayer game is hosted with --host and joined with --join; the
 * window then shows the lobby before the match, and the match runs in
 * lockstep with the other machines. Headless, --autopilot lets a computer
 * opponent play the local player of a multiplayer game. With --server the
 * program is the dedicated server of one game, without a player of its own.
 */

#include "engine/data/settings.h"
#include "engine/data/view.h"
#include "engine/platform/graphics.h"
#include "engine/platform/platform.h"
#include "engine/render/camera.h"
#include "engine/terrain/terrainSet.h"
#include "engine/ui/videoScreen.h"
#include "engine/video/videoControls.h"
#include "engine/video/videoPlayer.h"
#include "strategy/application/dedicatedServer.h"
#include "strategy/application/frontEnd.h"
#include "strategy/application/gameMenu.h"
#include "strategy/application/gamePanels.h"
#include "strategy/application/headlessMultiplayer.h"
#include "strategy/application/lobbyScreen.h"
#include "strategy/audio/gameAudio.h"
#include "strategy/data/audioDefinitions.h"
#include "strategy/data/campaign.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/interface/chatPanel.h"
#include "strategy/interface/interface.h"
#include "strategy/match/match.h"
#include "strategy/multiplayer/multiplayerGame.h"
#include "strategy/multiplayer/multiplayerSession.h"
#include "strategy/render/renderer.h"
#include "strategy/simulation/world.h"

#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The settings that a run can change. Zero ticks means no limit. */
typedef struct Settings {
    /* A headless run draws its last tick into this PNG file when it is set. */
    const char* dumpPath;
    /*
     * A headless run saves the game it ends with into this file when it is
     * set; a headless multiplayer game writes there the saves the relay
     * asks for.
     */
    const char* savePath;
    /* This video plays as a cut-scene before the game, when it is set. */
    const char* videoPath;
    /* The address of a multiplayer game to join, and the player's name in it. */
    const char* joinAddress;
    const char* playerName;
    /* The game's opponent for the lobby's slots and for players who leave. */
    const char* computerOpponent;
    /* The game's name, which the window's title shows. */
    const char* gameName;
    /* The mods of --mod, folders or .phm files, in their load order. */
    const char* modPaths[MODS_MAX];
    /* The folders of the game and its mods, where every asset is found. */
    ContentFolders content;
    MatchSettings match;
    uint32_t tickLimit;
    /* The view replaces the game's own choice when viewChosen is set. */
    ViewProjection view;
    /* In a headless multiplayer game, the host asks every machine to save at this tick. */
    uint32_t saveTick;
    uint32_t modCount;
    /* In a headless multiplayer game, this computer opponent plays the local player. */
    MatchOpponent autopilot;
    /* A multiplayer game is hosted on this port when it is not zero, or joined at the address. */
    uint16_t hostPort;
    /* The program runs as the dedicated server of a game on this port when it is not zero. */
    uint16_t serverPort;
    bool headless;
    bool viewChosen;
    bool autopiloted;
    /* --no-intro: the game's intro video does not play before the menus. */
    bool skipIntro;
    /*
     * Whether the command line chose what to play. Without a choice the
     * window opens on the front end's menus.
     */
    bool startChosen;
} Settings;

/* The settings of a run that changes nothing; the game gives the folder and the map. */
static const Settings DEFAULT_SETTINGS = {
    .headless = false,
    .tickLimit = 0,
    .playerName = "Player",
    .match = {.seed = 1},
};

/* A headless run without a tick limit or a replay stops after this many ticks. */
static const uint32_t DEFAULT_HEADLESS_TICKS = 600;

/*
 * When a frame takes very long, for example while the window is dragged,
 * the simulation catches up by at most this many ticks. Otherwise slow
 * frames would cause ever more ticks and the game would never recover.
 */
static const uint64_t MAX_TICKS_PER_FRAME = 8;

static const uint64_t NANOSECONDS_PER_SECOND = 1000000000;

/*
 * The window shows the interface of this player in a game alone, and frame
 * dumps show its sidebar. Players count from zero here.
 */
static const uint8_t LOCAL_PLAYER = 0;

/* A frame dump leaves this many pixels of background around the map. */
static const float DUMP_MARGIN = 32.0F;

/* The game saves itself after every this many seconds of play, into one of this many files. */
static const uint32_t AUTOSAVE_SECONDS = 300;
static const uint32_t AUTOSAVE_COUNT = 3;

static const char INTERFACE_TAG[4] = {'I', 'N', 'T', 'F'};

enum {
    PATH_CAPACITY = 1024,
};

static void printUsage(const char* program) {
    fprintf(stderr, "usage: %s [--headless] [--ticks count] [--seed number]\n", program);
    fprintf(stderr, "               [--game folder] [--map name | --mission name]\n"
                    "               [--view front|isometric]\n"
                    "               [--record file.phr] [--replay file.phr]\n"
                    "               [--load file.phs] [--save file.phs]\n"
                    "               [--video file.webm]\n"
                    "               [--opponent player=script[:easy|normal|hard]] ...\n"
                    "               [--host port | --join host:port | --server port]\n"
                    "               [--name player]\n"
                    "               [--autopilot script[:easy|normal|hard]] [--save-at tick]\n"
                    "               [--mod folder|file.phm] ...\n"
                    "               [--no-fog] [--no-intro]\n"
                    "               [--dump file.png]\n");
}

/* Reads a whole decimal number between 1 and the maximum, inclusive. */
static bool parseNumber(const char* text, uint64_t maximum, uint64_t* result) {
    char* end = NULL;
    unsigned long long value = strtoull(text, &end, 10);
    if (text[0] < '0' || text[0] > '9' || *end != '\0' || value == 0 || value > maximum) {
        return false;
    }
    *result = value;
    return true;
}

/* Reads an option that takes a text value, which must not be empty. */
static bool parseText(const char* option, const char* name, const char* value,
                      const char** result) {
    if (strcmp(option, name) != 0 || value[0] == '\0') {
        return false;
    }
    *result = value;
    return true;
}

/*
 * Reads an opponent such as "2=standard:hard": the player it plays,
 * counted from 1 as in map.lua, the name of its script in the game's
 * opponents folder and, optionally, its difficulty, which is normal unless
 * it is given.
 */
static bool parseOpponent(const char* text, MatchSettings* match) {
    char* end = NULL;
    unsigned long player = strtoul(text, &end, 10);
    if (text[0] < '1' || text[0] > '9' || *end != '=' || player > WORLD_MAX_PLAYERS ||
        match->opponentCount == WORLD_MAX_PLAYERS) {
        return false;
    }
    MatchOpponent* opponent = &match->opponents[match->opponentCount];
    *opponent = (MatchOpponent){.player = (uint8_t)(player - 1), .difficulty = OPPONENT_NORMAL};
    const char* name = end + 1;
    const char* colon = strchr(name, ':');
    size_t length = colon != NULL ? (size_t)(colon - name) : strlen(name);
    if (length == 0 || length >= sizeof opponent->script ||
        (colon != NULL && !opponentParseDifficulty(colon + 1, &opponent->difficulty))) {
        return false;
    }
    memcpy(opponent->script, name, length);
    opponent->script[length] = '\0';
    match->opponentCount++;
    return true;
}

/* Reads a computer opponent without a player, such as "standard:hard", as --autopilot takes it. */
static bool parseScript(const char* text, MatchOpponent* opponent) {
    *opponent = (MatchOpponent){.difficulty = OPPONENT_NORMAL};
    const char* colon = strchr(text, ':');
    size_t length = colon != NULL ? (size_t)(colon - text) : strlen(text);
    if (length == 0 || length >= sizeof opponent->script ||
        (colon != NULL && !opponentParseDifficulty(colon + 1, &opponent->difficulty))) {
        return false;
    }
    memcpy(opponent->script, text, length);
    opponent->script[length] = '\0';
    return true;
}

static bool parseSettings(const ApplicationGame* game, int argumentCount, char** arguments,
                          Settings* settings) {
    *settings = DEFAULT_SETTINGS;
    MatchSettings* match = &settings->match;
    match->gameFolder = game->dataFolder;
    match->mapName = game->defaultMap;
    match->code = &game->code;
    settings->computerOpponent = game->computerOpponent;
    settings->gameName = game->name;
    for (int index = 1; index < argumentCount; index++) {
        const char* option = arguments[index];
        const char* value = index + 1 < argumentCount ? arguments[index + 1] : "";
        uint64_t number = 0;
        if (strcmp(option, "--headless") == 0) {
            settings->headless = true;
            continue;
        }
        if (strcmp(option, "--no-fog") == 0) {
            match->fogDisabled = true;
            continue;
        }
        if (strcmp(option, "--no-intro") == 0) {
            settings->skipIntro = true;
            continue;
        }
        if (strcmp(option, "--ticks") == 0 && parseNumber(value, UINT32_MAX, &number)) {
            settings->tickLimit = (uint32_t)number;
        } else if (strcmp(option, "--save-at") == 0 && parseNumber(value, UINT32_MAX, &number)) {
            settings->saveTick = (uint32_t)number;
        } else if (strcmp(option, "--view") == 0 && viewParseProjection(value, &settings->view)) {
            settings->viewChosen = true;
        } else if (strcmp(option, "--seed") == 0 && parseNumber(value, UINT64_MAX, &number)) {
            match->seed = number;
        } else if (strcmp(option, "--opponent") == 0 && parseOpponent(value, match)) {
            /* The opponent was added to the match's settings. */
        } else if (strcmp(option, "--host") == 0 && parseNumber(value, UINT16_MAX, &number)) {
            settings->hostPort = (uint16_t)number;
        } else if (strcmp(option, "--server") == 0 && parseNumber(value, UINT16_MAX, &number)) {
            settings->serverPort = (uint16_t)number;
        } else if (strcmp(option, "--mod") == 0 && value[0] != '\0' &&
                   settings->modCount < MODS_MAX) {
            settings->modPaths[settings->modCount++] = value;
        } else if (strcmp(option, "--autopilot") == 0 && parseScript(value, &settings->autopilot)) {
            settings->autopiloted = true;
        } else if (!parseText(option, "--game", value, &match->gameFolder) &&
                   !parseText(option, "--map", value, &match->mapName) &&
                   !parseText(option, "--mission", value, &match->missionName) &&
                   !parseText(option, "--record", value, &match->recordPath) &&
                   !parseText(option, "--replay", value, &match->replayPath) &&
                   !parseText(option, "--load", value, &match->loadPath) &&
                   !parseText(option, "--save", value, &settings->savePath) &&
                   !parseText(option, "--video", value, &settings->videoPath) &&
                   !parseText(option, "--join", value, &settings->joinAddress) &&
                   !parseText(option, "--name", value, &settings->playerName) &&
                   !parseText(option, "--dump", value, &settings->dumpPath)) {
            return false;
        }
        index++;
    }
    settings->startChosen = match->mapName != game->defaultMap || match->missionName != NULL ||
                            match->loadPath != NULL || match->replayPath != NULL ||
                            settings->hostPort != 0 || settings->joinAddress != NULL ||
                            match->opponentCount > 0 || settings->tickLimit != 0 ||
                            settings->videoPath != NULL || settings->dumpPath != NULL;
    return true;
}

static Match* startMatch(const MatchSettings* settings) {
    Match* match = malloc(sizeof *match);
    if (match == NULL) {
        fprintf(stderr, "phantom: there is not enough memory for the match\n");
        return NULL;
    }
    if (!matchStart(match, settings)) {
        fprintf(stderr, "phantom: %s\n", match->error);
        free(match);
        return NULL;
    }
    return match;
}

/* Ends the match and reports a failed recording. It returns whether all went well. */
static bool endMatch(Match* match) {
    bool written = matchEnd(match);
    if (!written) {
        fprintf(stderr, "phantom: the replay could not be written completely\n");
    }
    free(match);
    return written;
}

/* Prints the outcome of a playback. It returns whether the replay was reproduced. */
static bool reportReplay(const Match* match) {
    if (match->reader.broken) {
        printf("replay broken after tick %" PRIu32 "\n", match->world.tick);
        return false;
    }
    if (match->firstMismatchTick != 0) {
        printf("replay differs from tick %" PRIu32 "\n", match->firstMismatchTick);
        return false;
    }
    printf("replay verified: %" PRIu32 " ticks, %" PRIu32 " hashes match\n", match->world.tick,
           match->hashesChecked);
    return true;
}

static bool shouldStop(const Match* match, const Settings* settings) {
    if (settings->tickLimit != 0 && match->world.tick >= settings->tickLimit) {
        return true;
    }
    return (match->replaying && match->replayFinished) || matchMissionOver(match);
}

/* Prints how the mission ended for every player whose outcome is decided, and its errors. */
static void reportMission(const Match* match) {
    const MissionStatus* status = matchMissionStatus(match);
    if (status == NULL) {
        return;
    }
    printf("mission:");
    const char* separator = " ";
    for (uint32_t player = 0; player < match->world.playerCount; player++) {
        if (status->outcomes[player] != MISSION_UNDECIDED) {
            printf("%splayer %u %s", separator, player + 1,
                   status->outcomes[player] == MISSION_WON ? "won" : "lost");
            separator = ", ";
        }
    }
    printf("%s\n", status->over ? "" : " undecided");
    if (missionErrorCount(match->mission) > 0) {
        printf("mission: %u script errors, the last: %s\n", missionErrorCount(match->mission),
               missionLastError(match->mission));
    }
}

/* Reports the failures of the mods' Lua behaviours, if any failed. */
static void reportBehaviours(const Match* match) {
    if (match->behaviours != NULL && behavioursErrorCount(match->behaviours) > 0) {
        printf("behaviours: %u errors, the last: %s\n", behavioursErrorCount(match->behaviours),
               behavioursLastError(match->behaviours));
    }
}

/* Returns the game's view, with the projection that the command line chose, if any. */
static ViewDefinition chosenView(const Match* match, const Settings* settings) {
    ViewDefinition view = match->definitions.view;
    if (settings->viewChosen) {
        view.projection = settings->view;
    }
    return view;
}

/* Creates the renderer for the match's map, with the terrain set that the map names. */
static Renderer* createRenderer(Platform* platform, const Match* match, const Settings* settings) {
    TerrainSet terrainSet;
    char error[MATCH_ERROR_CAPACITY];
    if (!definitionsLoadTerrainSet(&settings->content, match->map.terrainSet, &match->definitions,
                                   &terrainSet, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return NULL;
    }
    ViewDefinition view = chosenView(match, settings);
    return rendererCreate(platform, &match->definitions, &view, &match->map, &terrainSet,
                          &settings->content);
}

/* Draws one frame of the scene offscreen and writes it to the file. */
static bool saveFrame(Platform* platform, Renderer* renderer, const Camera* camera,
                      const RenderScene* scene, const char* path) {
    renderFrame(renderer, camera, scene);
    GraphicsImage image;
    if (!graphicsReadFrame(platform, &image)) {
        return false;
    }
    bool saved = graphicsSaveImage(path, &image);
    graphicsFreeImage(&image);
    return saved;
}

/*
 * Draws the scene of a frame dump: the last tick of the match, with the
 * sidebar of the local player along the right edge of the image.
 */
static bool drawDump(Platform* platform, Renderer* renderer, const Camera* camera,
                     const Match* match, const char* path) {
    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    Interface* interface = malloc(sizeof *interface);
    bool saved = false;
    if (snapshot != NULL && interface != NULL) {
        worldPublish(&match->world, snapshot);
        interfaceCreate(interface, LOCAL_PLAYER);
        InterfaceView view = {
            .definitions = &match->definitions,
            .map = &match->map,
            .snapshot = snapshot,
            .windowWidth = camera->viewWidth + SIDEBAR_WIDTH,
            .windowHeight = camera->viewHeight,
            .fonts = rendererFonts(renderer),
            .mission = matchMissionStatus(match),
        };
        interfaceDescribe(interface, &view);
        RenderOverlay overlay = {0};
        RenderPanel panel;
        interfacePanel(interface, &panel);
        RenderScene scene = {
            &match->definitions, &match->map, snapshot, snapshot, 1.0F, &overlay, &panel, NULL,
            &match->craters,     -1};
        saved = saveFrame(platform, renderer, camera, &scene, path);
    }
    free(interface);
    free(snapshot);
    return saved;
}

/*
 * Draws the last tick of a headless run into a PNG file, in an image just
 * large enough to show the whole map in the chosen view, with the sidebar
 * beside it.
 */
static bool dumpFrame(const Match* match, const Settings* settings) {
    ViewDefinition view = chosenView(match, settings);
    Camera camera;
    cameraCreate(&camera, &view, (float)match->map.width, (float)match->map.height);
    float width = 0.0F;
    float height = 0.0F;
    cameraMapExtent(&camera, &width, &height);
    int mapWidth = (int)ceilf(width + 2.0F * DUMP_MARGIN);
    int imageHeight = (int)ceilf(height + 2.0F * DUMP_MARGIN);
    cameraSetViewSize(&camera, (float)mapWidth, (float)imageHeight);
    Platform* platform = platformCreateOffscreen(mapWidth + SIDEBAR_WIDTH, imageHeight);
    Renderer* renderer = platform == NULL ? NULL : createRenderer(platform, match, settings);
    bool saved =
        renderer != NULL && drawDump(platform, renderer, &camera, match, settings->dumpPath);
    if (renderer != NULL) {
        rendererDestroy(renderer);
    }
    if (platform != NULL) {
        platformDestroy(platform);
    }
    if (saved) {
        printf("frame saved to %s\n", settings->dumpPath);
    }
    return saved;
}

/* Saves the match without an interface section, as a headless run ends with it. */
static bool saveHeadless(Match* match, const char* path) {
    char error[MATCH_ERROR_CAPACITY];
    if (!matchSave(match, path, NULL, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    printf("game saved to %s\n", path);
    return true;
}

/*
 * Plays a video without a window or sound, as fast as it decodes, and
 * reports how many pictures it showed and how long it lasted.
 */
static bool playHeadlessVideo(const char* path) {
    char error[VIDEO_ERROR_CAPACITY];
    VideoPlayer* player = videoPlayerOpen(NULL, path, NULL, 0.0, error, sizeof error);
    if (player == NULL) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    while (!videoPlayerFinished(player)) {
        videoPlayerAdvance(player, 1.0 / 30.0);
    }
    printf("video: %u pictures, %.1f seconds\n", videoPlayerPicturesShown(player),
           videoPlayerTime(player));
    videoPlayerClose(player);
    return true;
}

static int runHeadless(const Settings* settings) {
    if (settings->videoPath != NULL && !playHeadlessVideo(settings->videoPath)) {
        return EXIT_FAILURE;
    }
    Match* match = startMatch(&settings->match);
    if (match == NULL) {
        return EXIT_FAILURE;
    }
    /* The tick limit is the tick on which the run stops, so a loaded game counts on from its own.
     */
    Settings limited = *settings;
    if (limited.tickLimit == 0 && !match->replaying) {
        limited.tickLimit = match->world.tick + DEFAULT_HEADLESS_TICKS;
    }
    while (!shouldStop(match, &limited)) {
        matchStep(match);
    }
    printf("tick %" PRIu32 " hash 0x%016" PRIx64 "\n", match->world.tick, worldHash(&match->world));
    reportMission(match);
    reportBehaviours(match);
    bool reproduced = !match->replaying || reportReplay(match);
    bool dumped = settings->dumpPath == NULL || dumpFrame(match, settings);
    bool saved = settings->savePath == NULL || saveHeadless(match, settings->savePath);
    bool written = endMatch(match);
    return reproduced && dumped && saved && written ? EXIT_SUCCESS : EXIT_FAILURE;
}

/* The screen keeps the state of the window that lives across frames. */
typedef struct Screen {
    Platform* platform;
    Renderer* renderer;
    WorldSnapshot* previous;
    WorldSnapshot* current;
    /* The sound of the match, or NULL when the game has none or it could not be loaded. */
    GameAudio* audio;
    /* The cut-scene that holds the game, and the video in a panel over the map, or NULL. */
    VideoPlayer* cutscene;
    VideoPlayer* panelVideo;
    /* The video whose sound the audio plays, one of the two above, or NULL. */
    const VideoPlayer* soundingVideo;
    /* The network of a multiplayer game, or NULL for a game alone. */
    MultiplayerSession* session;
    /*
     * The local player's view under the fog of war, published from the
     * world after every tick, or not shown when showsFog is false, as
     * without the fog or while a replay plays.
     */
    uint8_t* visibilityCells;
    VisibilityView visibility;
    /* The menu over the match, its widgets and the panel they draw into with the interface's. */
    WidgetContext menuWidgets;
    PanelList menuPanel;
    Interface interface;
    /* This counts the autosaves of the session, which take the files in turn. */
    uint32_t autosaveCount;
    /* The last videos that the mission asked for, by tick and name, so each plays once. */
    uint32_t seenCutsceneTick;
    uint32_t seenPanelVideoTick;
    /* What the window has told the player about the network already. */
    uint32_t replacementsShown;
    uint32_t savesShown;
    GameMenu menu;
    GameMenuChoice menuChoice;
    /* Whether a game's panel lay under the mouse or held it in the last frame. */
    bool panelsTookMouse;
    /* The chat of a multiplayer game, whose line, while open, takes the keys. */
    ChatPanel chat;
    /* The player's settings, read when the match starts, and the keys they bind. */
    GameSettings playerSettings;
    KeyBindings keyBindings;
    Camera camera;
    PlatformInput input;
    /* The player whose interface the window shows: the first, or the slot of a multiplayer game. */
    uint8_t localPlayer;
    bool desyncShown;
    bool lostShown;
    bool stalled;
    bool showsFog;
    bool waitingShown;
    /* How the last match ended for the player: left for the menus, the game quit, or won. */
    bool leave;
    bool quit;
    bool continueCampaign;
    /* Whether the match is a mission of a campaign, and whether the player won the last mission. */
    bool inCampaign;
    bool missionWon;
    bool missionDecided;
    /* The music that the mission chose last, which the audio plays. */
    char missionMusic[MISSION_KEY_CAPACITY];
    char seenCutscene[MISSION_KEY_CAPACITY];
    char seenPanelVideo[MISSION_KEY_CAPACITY];
    /* The player's folder for the game, where quick saves and autosaves go, or empty for none. */
    char saveFolder[PATH_CAPACITY];
    /* Where a multiplayer game is saved when the host asks, and the file for a joiner's game. */
    char multiplayerSavePath[PATH_CAPACITY];
    char multiplayerScratchPath[PATH_CAPACITY];
} Screen;

/* The sound queued for the sound card is heard this long after the mixer has taken it. */
static const double SOUND_LATENCY = 0.06;

/*
 * Writes the path of a video's subtitles: the stem followed by the
 * language and .srt, or by en.srt when there are none in the language.
 */
static void chooseSubtitles(const char* stem, const char* language, char path[PATH_CAPACITY]) {
    snprintf(path, PATH_CAPACITY, "%s.%s.srt", stem, language);
    FILE* subtitles = fopen(path, "rb");
    if (subtitles != NULL) {
        fclose(subtitles);
    } else {
        snprintf(path, PATH_CAPACITY, "%s.en.srt", stem);
    }
}

/*
 * Stops a video, its sound first, because the mixer pulls from it. The
 * audio plays one stream, so another video's sound plays on.
 */
static void stopVideo(Screen* screen, VideoPlayer** player) {
    if (*player == NULL) {
        return;
    }
    if (screen->audio != NULL && screen->soundingVideo == *player) {
        gameAudioStopStream(screen->audio);
        screen->soundingVideo = NULL;
    }
    videoPlayerClose(*player);
    *player = NULL;
}

/*
 * Starts the video whose path is the stem followed by .webm, as a
 * cut-scene or in a panel, with the subtitles of the stem followed by the
 * player's language and .srt, or by en.srt when there are none in it. A
 * cut-scene stops a panel video, and its sound hushes the game's music; a
 * panel video that starts while a cut-scene plays stays silent, as the
 * audio plays one video's sound.
 */
static void startVideo(Screen* screen, const char* stem, bool cutscene) {
    char videoPath[PATH_CAPACITY];
    char subtitlePath[PATH_CAPACITY];
    snprintf(videoPath, sizeof videoPath, "%s.webm", stem);
    chooseSubtitles(stem, screen->playerSettings.language, subtitlePath);
    stopVideo(screen, &screen->panelVideo);
    VideoPlayer** slot = cutscene ? &screen->cutscene : &screen->panelVideo;
    stopVideo(screen, slot);
    char error[VIDEO_ERROR_CAPACITY];
    double latency = screen->audio != NULL ? SOUND_LATENCY : 0.0;
    *slot =
        videoPlayerOpen(screen->platform, videoPath, subtitlePath, latency, error, sizeof error);
    if (*slot == NULL) {
        fprintf(stderr, "phantom: %s\n", error);
        return;
    }
    if (screen->audio != NULL && (cutscene || screen->cutscene == NULL)) {
        gameAudioPlayStream(screen->audio, videoPlayerSoundStream(*slot), cutscene);
        screen->soundingVideo = *slot;
    }
}

/*
 * Starts a video of the videos folder by its name, from the last mod that
 * brings it or else the game, where its subtitles lie beside it.
 */
static void startNamedVideo(Screen* screen, const ContentFolders* content, const char* name,
                            bool cutscene) {
    char file[PATH_CAPACITY];
    snprintf(file, sizeof file, "videos/%s.webm", name);
    char stem[PATH_CAPACITY * 2];
    snprintf(stem, sizeof stem, "%s/videos/%s", contentFolderOf(content, file), name);
    startVideo(screen, stem, cutscene);
}

/* Starts the video of the command line as a cut-scene; its path must end in .webm. */
static void startCommandLineVideo(Screen* screen, const char* path) {
    char stem[PATH_CAPACITY];
    snprintf(stem, sizeof stem, "%s", path);
    size_t length = strlen(stem);
    if (length > 5 && strcmp(stem + length - 5, ".webm") == 0) {
        stem[length - 5] = '\0';
        startVideo(screen, stem, true);
    } else {
        fprintf(stderr, "phantom: %s: a video must be a .webm file\n", path);
    }
}

/* Starts the videos that the mission asked for since it was last looked at. */
static void startMissionVideos(const Match* match, Screen* screen, const ContentFolders* content) {
    const MissionStatus* status = matchMissionStatus(match);
    if (status == NULL) {
        return;
    }
    if (status->cutscene[0] != '\0' && (status->cutsceneTick != screen->seenCutsceneTick ||
                                        strcmp(status->cutscene, screen->seenCutscene) != 0)) {
        screen->seenCutsceneTick = status->cutsceneTick;
        snprintf(screen->seenCutscene, sizeof screen->seenCutscene, "%s", status->cutscene);
        startNamedVideo(screen, content, status->cutscene, true);
    }
    if (status->panelVideo[0] != '\0' &&
        (status->panelVideoTick != screen->seenPanelVideoTick ||
         strcmp(status->panelVideo, screen->seenPanelVideo) != 0)) {
        screen->seenPanelVideoTick = status->panelVideoTick;
        snprintf(screen->seenPanelVideo, sizeof screen->seenPanelVideo, "%s", status->panelVideo);
        startNamedVideo(screen, content, status->panelVideo, false);
    }
}

/* Describes a playing video for the interface. */
static InterfaceVideo viewOfVideo(const VideoPlayer* player) {
    InterfaceVideo video = {.picture = videoPlayerPicture(player),
                            .subtitle = videoPlayerSubtitle(player),
                            .paused = videoPlayerPaused(player),
                            .transparent = videoPlayerTransparent(player)};
    videoPlayerSize(player, &video.width, &video.height);
    return video;
}

/*
 * Carries out what the player asked of the cut-scene, moves the videos on
 * by the time of the frame, and ends a cut-scene that has finished or that
 * the player skipped, and a panel video that has finished.
 */
static void advanceVideos(Screen* screen, double seconds) {
    if (screen->cutscene != NULL) {
        bool skipped = videoControlsApply(&screen->interface.cutsceneControls, screen->cutscene);
        videoPlayerAdvance(screen->cutscene, seconds);
        if (videoPlayerFinished(screen->cutscene) || skipped) {
            stopVideo(screen, &screen->cutscene);
        }
    }
    screen->interface.cutsceneControls = (VideoControls){0};
    if (screen->panelVideo != NULL) {
        videoPlayerAdvance(screen->panelVideo, seconds);
        if (videoPlayerFinished(screen->panelVideo)) {
            stopVideo(screen, &screen->panelVideo);
        }
    }
}

/* Writes the path of a saved game in the player's folder, or returns false when there is none. */
static bool savedGamePath(const Screen* screen, const char* name, char* path) {
    if (screen->saveFolder[0] == '\0') {
        return false;
    }
    int length = snprintf(path, PATH_CAPACITY, "%s%s.phs", screen->saveFolder, name);
    return length > 0 && length < PATH_CAPACITY;
}

/* Returns the local player's view for the parts that draw and sound, or NULL for all. */
static const VisibilityView* viewOf(const Screen* screen) {
    return screen->showsFog ? &screen->visibility : NULL;
}

/* A saved game's thumbnail is at most this many pixels along its longer edge. */
static const uint32_t THUMBNAIL_EDGE = 192;

/*
 * Draws the thumbnail of a saved game from the snapshot the window shows,
 * as the local player sees it. It leaves the image empty when it cannot.
 */
static void drawThumbnail(Match* match, Screen* screen, GraphicsImage* image) {
    RenderOverlay overlay = {.localPlayer = screen->interface.localPlayer};
    RenderScene scene = {.definitions = &match->definitions,
                         .map = &match->map,
                         .previous = screen->current,
                         .current = screen->current,
                         .blend = 1.0F,
                         .overlay = &overlay,
                         .visibility = viewOf(screen)};
    if (screen->renderer == NULL || screen->current == NULL ||
        !rendererThumbnail(screen->renderer, &scene, THUMBNAIL_EDGE, image)) {
        *image = (GraphicsImage){0};
    }
}

/* Saves the match with the interface's section and reports the result on the screen. */
static void saveScreen(Match* match, Screen* screen, const char* name, const char* notice) {
    char path[PATH_CAPACITY];
    if (!savedGamePath(screen, name, path)) {
        interfaceShowNotice(&screen->interface, "There is no folder for saved games");
        return;
    }
    ByteWriter interfaceBytes = {0};
    interfaceSave(&screen->interface, &screen->camera, &interfaceBytes);
    SaveSection section = {.version = INTERFACE_STATE_VERSION,
                           .bytes = interfaceBytes.bytes,
                           .size = interfaceBytes.size};
    memcpy(section.tag, INTERFACE_TAG, sizeof section.tag);
    GraphicsImage thumbnail;
    drawThumbnail(match, screen, &thumbnail);
    MatchSaveExtras extras = {.sections = &section,
                              .sectionCount = 1,
                              .thumbnail = thumbnail.pixels,
                              .thumbnailWidth = (uint32_t)thumbnail.width,
                              .thumbnailHeight = (uint32_t)thumbnail.height};
    char error[MATCH_ERROR_CAPACITY];
    bool saved = !interfaceBytes.failed && matchSave(match, path, &extras, error, sizeof error);
    byteWriterRelease(&interfaceBytes);
    graphicsFreeImage(&thumbnail);
    if (saved) {
        interfaceShowNotice(&screen->interface, notice);
        return;
    }
    fprintf(stderr, "phantom: %s\n", error);
    interfaceShowNotice(&screen->interface, match->replaying ? "A replay cannot be saved"
                                                             : "The game could not be saved");
}

/* After every five minutes of play the game saves itself into the next of the autosaves. */
static void autosave(Match* match, Screen* screen) {
    uint32_t interval = AUTOSAVE_SECONDS * match->definitions.ticksPerSecond;
    if (match->replaying || match->world.tick % interval != 0) {
        return;
    }
    char name[16];
    snprintf(name, sizeof name, "autosave%u", screen->autosaveCount % AUTOSAVE_COUNT + 1);
    screen->autosaveCount++;
    saveScreen(match, screen, name, "Game saved automatically");
}

/*
 * Plays the sounds that the mission asked for on the last tick, in the
 * middle of their cells, and changes the music when the mission chose
 * another piece. A loaded mission's music starts on its first tick.
 */
static void playMissionSounds(const Match* match, Screen* screen) {
    const MissionStatus* status = matchMissionStatus(match);
    if (status == NULL) {
        return;
    }
    for (uint32_t number = 0; status->soundTick == match->world.tick && number < status->soundCount;
         number++) {
        const MissionSound* sound = &status->sounds[number];
        gameAudioPlayFile(screen->audio, sound->path, sound->placed, (float)sound->x + 0.5F,
                          (float)sound->y + 0.5F);
    }
    if (strcmp(status->music, screen->missionMusic) != 0) {
        snprintf(screen->missionMusic, sizeof screen->missionMusic, "%s", status->music);
        gameAudioPlayMusic(screen->audio, status->music);
    }
}

/* Brings the local player's view up to date from the world, when the fog is shown. */
static void publishVisibility(const Match* match, Screen* screen) {
    if (screen->showsFog) {
        worldPublishVisibility(&match->world, screen->localPlayer, screen->visibilityCells);
    }
}

/*
 * In a replay, the digit keys choose whose eyes the picture shows: 0
 * everything, as at the start, and a player's number that player's view
 * under the fog of war, sidebar and minimap. A digit that the player bound
 * to an action of the interface keeps that action.
 */
static void chooseReplayViewpoint(const Match* match, Screen* screen) {
    int32_t viewpoint =
        interfaceReplayViewpoint(&screen->input, &screen->keyBindings, match->world.playerCount);
    if (viewpoint < 0) {
        return;
    }
    char notice[INTERFACE_NOTICE_CAPACITY];
    if (viewpoint == 0) {
        screen->showsFog = false;
        snprintf(notice, sizeof notice, "Watching everything");
    } else {
        screen->localPlayer = (uint8_t)(viewpoint - 1);
        screen->interface.localPlayer = screen->localPlayer;
        screen->interface.selectionCount = 0;
        screen->showsFog = match->world.fogOfWar;
        publishVisibility(match, screen);
        if (screen->audio != NULL) {
            gameAudioSetLocalPlayer(screen->audio, screen->localPlayer);
        }
        snprintf(notice, sizeof notice, "Watching %s", match->map.players[viewpoint - 1].name);
    }
    interfaceShowNotice(&screen->interface, notice);
}

/*
 * Runs one tick of a multiplayer game when its turn has come. It returns
 * false while the turn has not arrived, and stops the game for good when
 * the turn cannot be taken.
 */
static bool stepMultiplayer(Match* match, Screen* screen, const Settings* settings) {
    if (screen->stalled) {
        return false;
    }
    MultiplayerStepSettings steps = {.gameFolder = settings->match.gameFolder,
                                     .replacement = {.difficulty = OPPONENT_NORMAL},
                                     .savePath = screen->multiplayerSavePath,
                                     .scratchPath = screen->multiplayerScratchPath};
    snprintf(steps.replacement.script, sizeof steps.replacement.script, "%s",
             settings->computerOpponent);
    MultiplayerStep step = multiplayerStep(&screen->session->client, match, &steps);
    if (step == MULTIPLAYER_FAILED) {
        screen->stalled = true;
        interfaceShowNotice(&screen->interface, "The game cannot go on on this machine");
    }
    return step == MULTIPLAYER_RAN;
}

/* Runs one tick, alone or in lockstep. It returns false when a multiplayer turn has not come. */
static bool advanceTick(Match* match, Screen* screen, const Settings* settings) {
    WorldSnapshot* swap = screen->previous;
    screen->previous = screen->current;
    screen->current = swap;
    if (screen->session != NULL) {
        if (!stepMultiplayer(match, screen, settings)) {
            screen->current = screen->previous;
            screen->previous = swap;
            return false;
        }
    } else {
        matchStep(match);
    }
    worldPublish(&match->world, screen->current);
    publishVisibility(match, screen);
    if (screen->audio != NULL) {
        gameAudioHandleTick(screen->audio, screen->current, viewOf(screen));
        playMissionSounds(match, screen);
    }
    /* Multiplayer games are not saved in this first part. */
    if (screen->session == NULL) {
        autosave(match, screen);
    }
    return true;
}

/* The interface's cues in their order, as the audio names them. */
static const AudioCue AUDIO_CUES[] = {
    [INTERFACE_CUE_CLICK] = AUDIO_CUE_CLICK,
    [INTERFACE_CUE_CANNOT] = AUDIO_CUE_CANNOT,
    [INTERFACE_CUE_SELECT] = AUDIO_CUE_SELECT,
    [INTERFACE_CUE_MOVE] = AUDIO_CUE_MOVE,
    [INTERFACE_CUE_ATTACK] = AUDIO_CUE_ATTACK,
    [INTERFACE_CUE_UNDER_ATTACK] = AUDIO_CUE_UNDER_ATTACK,
};

/* Returns the world direction of a screen direction, made one world unit long. */
static void groundDirection(const Camera* camera, float screenX, float screenY, float* x,
                            float* y) {
    cameraScreenOffsetToWorld(camera, screenX, screenY, x, y);
    float length = sqrtf(*x * *x + *y * *y);
    *x /= length;
    *y /= length;
}

/*
 * Returns the listener of the view: in its middle, hearing fully what lies
 * within half the view's width, which the camera measures in cells, and
 * facing up the screen, which the isometric view turns on the ground.
 */
static Listener listenerOfCamera(const Camera* camera) {
    Listener listener = {.x = camera->centreX,
                         .y = camera->centreY,
                         .reach = camera->viewWidth / (2.0F * camera->pixelsPerCell)};
    groundDirection(camera, 1.0F, 0.0F, &listener.rightX, &listener.rightY);
    /* Up the screen is a negative screen offset, as screen rows grow downward. */
    groundDirection(camera, 0.0F, -1.0F, &listener.awayX, &listener.awayY);
    return listener;
}

/*
 * Plays the interface's cues, puts the listener in the middle of the view
 * and keeps the sound card supplied.
 */
static void updateAudio(Screen* screen) {
    if (screen->audio == NULL) {
        return;
    }
    const Interface* interface = &screen->interface;
    for (uint32_t number = 0; number < interface->cueCount; number++) {
        const InterfaceCue* cue = &interface->cues[number];
        gameAudioCue(screen->audio, AUDIO_CUES[cue->kind], cue->entityType);
    }
    Listener listener = listenerOfCamera(&screen->camera);
    gameAudioListen(screen->audio, &listener);
    gameAudioUpdate(screen->audio);
}

/*
 * Draws one frame. The map fills the window left of the sidebar, so the
 * camera's view is that area, and the sidebar covers the rest.
 */
/* Tells whether the screen at the end of a mission covers the game. */
static bool showsEnd(const Match* match) {
    return matchMissionOver(match) && !match->replaying;
}

/*
 * Describes the chat of a multiplayer game over the map, and opens its
 * line when the chat key was pressed; the line takes the keys from the
 * next frame on, so the key that opened it does not also end it.
 */
static void describeChat(Screen* screen, const Fonts* fonts, float width, float height) {
    if (screen->session == NULL) {
        return;
    }
    bool wasTyping = screen->chat.typing;
    chatPanelDescribe(&screen->chat, &screen->menuWidgets, fonts, width, height,
                      &screen->session->client);
    PlatformKey chatKey = interfaceKey(&screen->keyBindings, INTERFACE_ACTION_CHAT);
    if (!wasTyping && screen->input.keysPressed[chatKey]) {
        chatPanelOpen(&screen->chat, &screen->menuWidgets);
    }
}

/*
 * Adds the game's own panels over the interface's panel while nothing
 * covers the game, or else the game menu or the end of the mission, and
 * keeps what the player chose for the main loop.
 */
static void describeMenus(const Match* match, Screen* screen, RenderPanel* panel, float width,
                          float height, float seconds, bool covered) {
    PanelList* list = &screen->menuPanel;
    list->count = 0;
    for (uint32_t number = 0; number < panel->count && number < PANEL_MAX_ITEMS; number++) {
        list->items[list->count++] = panel->items[number];
    }
    const Fonts* fonts = rendererFonts(screen->renderer);
    widgetsBegin(&screen->menuWidgets, list, fonts, &screen->input,
                 (WidgetFrame){seconds, width, height});
    screen->menuChoice = GAME_MENU_NOTHING;
    if (!covered) {
        if (screen->cutscene == NULL) {
            gamePanelsDescribe(match->code, &screen->menuWidgets, fonts, &match->definitions,
                               screen->current, screen->localPlayer, width - SIDEBAR_WIDTH, height);
        }
        describeChat(screen, fonts, width - SIDEBAR_WIDTH, height);
    } else if (screen->menu.page != GAME_MENU_CLOSED) {
        screen->menuChoice =
            gameMenuDescribe(&screen->menu, &screen->menuWidgets, fonts, width, height,
                             &screen->playerSettings, &screen->keyBindings, !match->replaying);
    } else {
        screen->menuChoice =
            gameMenuDescribeEnd(&screen->menuWidgets, fonts, width, height,
                                matchMissionStatus(match), screen->localPlayer, screen->inCampaign);
    }
    screen->panelsTookMouse = !covered && screen->menuWidgets.mouseUsed;
    if (widgetsEnd(&screen->menuWidgets)) {
        if (widgetsWantText(&screen->menuWidgets)) {
            platformStartTextInput(screen->platform);
        } else {
            platformStopTextInput(screen->platform);
        }
    }
    *panel = (RenderPanel){list->items, list->count};
}

static void drawFrame(Match* match, Screen* screen, float blend, float seconds) {
    if (screen->session != NULL) {
        chatPanelUpdate(&screen->chat, &screen->session->client, seconds);
    }
    int width = 0;
    int height = 0;
    platformWindowSize(screen->platform, &width, &height);
    float mapWidth = fmaxf((float)width - SIDEBAR_WIDTH, 1.0F);
    cameraSetViewSize(&screen->camera, mapWidth, (float)height);
    CommandQueue* queue = match->replaying ? NULL : &match->queue;
    if (screen->session != NULL) {
        /* In lockstep the local player's orders go out to the relay rather than into the match. */
        queue = screen->stalled ? NULL : &match->outbox;
    }
    InterfaceView view = {
        .definitions = &match->definitions,
        .map = &match->map,
        .snapshot = screen->current,
        .queue = queue,
        .windowWidth = (float)width,
        .windowHeight = (float)height,
        .fonts = rendererFonts(screen->renderer),
        .visibility = viewOf(screen),
        .mission = matchMissionStatus(match),
        .keys = &screen->keyBindings,
    };
    InterfaceVideo cutscene = {0};
    InterfaceVideo panelVideo = {0};
    if (screen->cutscene != NULL) {
        cutscene = viewOfVideo(screen->cutscene);
        view.cutscene = &cutscene;
    }
    if (screen->panelVideo != NULL) {
        panelVideo = viewOfVideo(screen->panelVideo);
        view.panelVideo = &panelVideo;
    }
    /* While a menu covers the game, the interface hears nothing of the mouse and the keys. */
    bool covered = screen->menu.page != GAME_MENU_CLOSED || showsEnd(match);
    PlatformInput quiet = {.mouseX = -1.0F, .mouseY = -1.0F};
    /* A game's panel that held the mouse in the last frame keeps its clicks from the map. */
    PlatformInput heard = screen->input;
    if (screen->panelsTookMouse) {
        heard.leftPressed = false;
        heard.rightPressed = false;
        heard.wheel = 0.0F;
    }
    /* While the chat's line is open, the keys are the line's alone. */
    if (screen->chat.typing) {
        memset(heard.keys, 0, sizeof heard.keys);
        memset(heard.keysPressed, 0, sizeof heard.keysPressed);
    }
    interfaceUpdate(&screen->interface, covered ? &quiet : &heard, &screen->camera, &view, seconds);
    RenderOverlay overlay;
    interfaceOverlay(&screen->interface, &overlay);
    RenderPanel panel;
    interfacePanel(&screen->interface, &panel);
    describeMenus(match, screen, &panel, (float)width, (float)height, seconds, covered);
    RenderScene scene = {&match->definitions,
                         &match->map,
                         screen->previous,
                         screen->current,
                         blend,
                         &overlay,
                         &panel,
                         viewOf(screen),
                         &match->craters,
                         viewOf(screen) != NULL ? screen->interface.localPlayer : -1};
    renderFrame(screen->renderer, &screen->camera, &scene);
    updateAudio(screen);
}

/*
 * Starts the match of the quick save, or returns NULL and tells the player
 * why not, in which case the current game goes on.
 */
static Match* quickLoad(const Settings* settings, Screen* screen) {
    char path[PATH_CAPACITY];
    if (!savedGamePath(screen, "quicksave", path)) {
        interfaceShowNotice(&screen->interface, "There is no folder for saved games");
        return NULL;
    }
    MatchSettings loading = {.gameFolder = settings->match.gameFolder,
                             .code = settings->match.code,
                             .mods = settings->match.mods,
                             .loadPath = path};
    Match* loaded = startMatch(&loading);
    if (loaded == NULL) {
        interfaceShowNotice(&screen->interface, "The quick save could not be loaded");
    }
    return loaded;
}

/* Carries out what the player asked for with F5 or F9, and returns a loaded match or NULL. */
static Match* handleSaveKeys(Match* match, Screen* screen, const Settings* settings) {
    Interface* interface = &screen->interface;
    Match* loaded = NULL;
    if (screen->session != NULL && (interface->quickSaveAsked || interface->quickLoadAsked)) {
        if (interface->quickLoadAsked) {
            interfaceShowNotice(interface, "A multiplayer game is resumed with --host and --load");
        } else if (multiplayerHosting(screen->session) &&
                   netServerRequestSave(screen->session->server)) {
            interfaceShowNotice(interface, "Every machine saves the game");
        } else {
            interfaceShowNotice(interface, "Only the host can save a multiplayer game");
        }
        interface->quickSaveAsked = false;
        interface->quickLoadAsked = false;
        return NULL;
    }
    if (interface->quickSaveAsked) {
        saveScreen(match, screen, "quicksave", "Game saved");
    }
    if (interface->quickLoadAsked) {
        loaded = quickLoad(settings, screen);
    }
    interface->quickSaveAsked = false;
    interface->quickLoadAsked = false;
    return loaded;
}

/*
 * Runs the main loop of one match. The simulation advances in fixed ticks
 * paid for out of an accumulator of elapsed time, and every frame is drawn
 * between the last two ticks, using the time left in the accumulator as
 * the blend. It returns the match of a quick load that should follow, or
 * NULL when the window was closed or the tick limit reached.
 */
/*
 * Tells the player once about what happened on the network: the machines
 * drifting apart, which also writes a saved game of this machine's state
 * for comparing, players leaving, and a lost connection.
 */
static void reportNetwork(Match* match, Screen* screen) {
    const NetClient* client = &screen->session->client;
    if (client->desynced && !screen->desyncShown) {
        screen->desyncShown = true;
        char name[PATH_CAPACITY];
        snprintf(name, sizeof name, "desync turn %u player %u", client->desyncTurn,
                 screen->localPlayer + 1);
        saveScreen(match, screen, name, "The machines disagree; this machine's state was saved");
        /* Beside the state lies the dump of the last turns, to lay beside the other machines'. */
        char dumpPath[PATH_CAPACITY];
        if (screen->saveFolder[0] != '\0' &&
            snprintf(dumpPath, sizeof dumpPath, "%s%s.txt", screen->saveFolder, name) <
                (int)sizeof dumpPath) {
            (void)multiplayerWriteDesyncDump(client, match, dumpPath);
        }
    }
    while (screen->replacementsShown < client->replacementCount) {
        const NetReplacement* leaver = &client->replacements[screen->replacementsShown++];
        char notice[INTERFACE_NOTICE_CAPACITY];
        snprintf(notice, sizeof notice, "%s left; the computer takes over",
                 match->map.players[leaver->slot].name);
        interfaceShowNotice(&screen->interface, notice);
    }
    if (client->savesWritten > screen->savesShown) {
        screen->savesShown = client->savesWritten;
        interfaceShowNotice(&screen->interface, "Game saved");
    }
    if (client->waiting && !screen->waitingShown) {
        char notice[INTERFACE_NOTICE_CAPACITY];
        snprintf(notice, sizeof notice, "Waiting %u seconds for %s", client->waitingSeconds,
                 match->map.players[client->waitingSlot].name);
        interfaceShowNotice(&screen->interface, notice);
    }
    screen->waitingShown = client->waiting;
    if (client->state == NET_CLIENT_LOST && !screen->lostShown) {
        screen->lostShown = true;
        interfaceShowNotice(&screen->interface, "The connection to the host was lost");
    }
}

/*
 * Acts on what the player chose in a menu over the match. It returns false
 * when the match ends: the player leaves it, quits the game or goes on in
 * the campaign.
 */
static bool actOnMenu(const Match* match, Screen* screen) {
    GameMenuChoice choice = screen->menuChoice;
    screen->menuChoice = GAME_MENU_NOTHING;
    switch (choice) {
    case GAME_MENU_SAVE:
        screen->interface.quickSaveAsked = true;
        return true;
    case GAME_MENU_SETTINGS_CHANGED:
        if (screen->saveFolder[0] != '\0') {
            settingsWrite(screen->saveFolder, &screen->playerSettings);
        }
        if (screen->audio != NULL) {
            gameAudioSetVolumes(screen->audio, &screen->playerSettings);
        }
        return true;
    case GAME_MENU_LEAVE:
        screen->leave = true;
        break;
    case GAME_MENU_QUIT:
        screen->quit = true;
        break;
    case GAME_MENU_CONTINUE:
        screen->continueCampaign = true;
        break;
    default:
        return true;
    }
    const MissionStatus* status = matchMissionStatus(match);
    screen->missionDecided = status != NULL && status->over;
    screen->missionWon =
        screen->missionDecided && status->outcomes[screen->localPlayer] == MISSION_WON;
    return false;
}

static Match* runMainLoop(Match* match, Screen* screen, const Settings* settings) {
    worldPublish(&match->world, screen->previous);
    worldPublish(&match->world, screen->current);
    uint64_t tickLength = NANOSECONDS_PER_SECOND / match->definitions.ticksPerSecond;
    uint64_t accumulator = 0;
    uint64_t lastTime = platformNanoseconds();
    bool reported = false;
    screen->menu.page = GAME_MENU_CLOSED;
    screen->menuChoice = GAME_MENU_NOTHING;
    while (platformPollEvents(screen->platform, &screen->input)) {
        PlatformKey menuKey = interfaceKey(&screen->keyBindings, INTERFACE_ACTION_GAME_MENU);
        if (screen->input.keysPressed[menuKey] && !showsEnd(match)) {
            gameMenuToggle(&screen->menu);
        }
        if (match->replaying) {
            chooseReplayViewpoint(match, screen);
        }
        uint64_t now = platformNanoseconds();
        uint64_t elapsed = now - lastTime;
        lastTime = now;
        accumulator += elapsed;
        if (accumulator > MAX_TICKS_PER_FRAME * tickLength) {
            accumulator = MAX_TICKS_PER_FRAME * tickLength;
        }
        /*
         * A cut-scene holds the game, and so does the game menu when the
         * player plays alone: no tick runs and no time is saved up for later.
         */
        bool paused = screen->menu.page != GAME_MENU_CLOSED && screen->session == NULL;
        if (screen->cutscene != NULL || paused) {
            accumulator = 0;
        }
        if (screen->session != NULL) {
            multiplayerUpdate(screen->session);
            reportNetwork(match, screen);
        }
        while (accumulator >= tickLength && !shouldStop(match, settings)) {
            if (!advanceTick(match, screen, settings)) {
                break;
            }
            startMissionVideos(match, screen, &settings->content);
            accumulator -= tickLength;
            if (screen->cutscene != NULL) {
                accumulator = 0;
            }
        }
        if (settings->tickLimit != 0 && match->world.tick >= settings->tickLimit) {
            return NULL;
        }
        /* A finished replay stays on the screen until the window is closed. */
        if (match->replaying && match->replayFinished && !reported) {
            reportReplay(match);
            reported = true;
        }
        /* While a multiplayer turn is late, time saves up; the picture waits at the last tick. */
        float blend = fminf((float)accumulator / (float)tickLength, 1.0F);
        if (shouldStop(match, settings)) {
            blend = 1.0F;
        }
        drawFrame(match, screen, blend, (float)elapsed / (float)NANOSECONDS_PER_SECOND);
        advanceVideos(screen, (double)elapsed / (double)NANOSECONDS_PER_SECOND);
        if (!actOnMenu(match, screen)) {
            return NULL;
        }
        Match* loaded = handleSaveKeys(match, screen, settings);
        if (loaded != NULL) {
            return loaded;
        }
    }
    screen->quit = true;
    return NULL;
}

/*
 * Starts the sound of the match with the volumes of the player's settings.
 * A game whose sounds cannot be loaded runs silently and says why.
 */
static GameAudio* startAudio(const Match* match, const Settings* settings,
                             const GameSettings* playerSettings, uint8_t localPlayer) {
    char error[MATCH_ERROR_CAPACITY] = "there is not enough memory for the sound";
    AudioDefinitions* definitions = malloc(sizeof *definitions);
    GameAudio* audio = NULL;
    if (definitions != NULL && audioDefinitionsLoad(&settings->content, &match->definitions,
                                                    definitions, error, sizeof error)) {
        audio = gameAudioCreate(&settings->content, definitions, localPlayer, true, error,
                                sizeof error);
    }
    free(definitions);
    if (audio == NULL) {
        fprintf(stderr, "phantom: the game runs without sound: %s\n", error);
        return NULL;
    }
    gameAudioSetVolumes(audio, playerSettings);
    return audio;
}

/*
 * Prepares the local player's view of a match played under the fog of war.
 * A replay starts by showing everything, and keeps the view ready for a
 * player's viewpoint, which the digit keys choose.
 */
static bool startFog(const Match* match, Screen* screen) {
    screen->showsFog = match->world.fogOfWar && !match->replaying;
    if (!match->world.fogOfWar) {
        return true;
    }
    size_t cellCount = (size_t)match->map.width * match->map.height;
    screen->visibilityCells = malloc(cellCount);
    if (screen->visibilityCells == NULL) {
        fprintf(stderr, "phantom: there is not enough memory for the fog of war\n");
        return false;
    }
    screen->visibility =
        (VisibilityView){screen->visibilityCells, match->map.width, match->map.height};
    publishVisibility(match, screen);
    return true;
}

/*
 * Prepares the screen for a match: the renderer for its map, the camera and
 * the interface, which a loaded game takes from its saved section, and the
 * sound.
 */
static bool beginScreen(Match* match, Screen* screen, const Settings* settings) {
    screen->renderer = createRenderer(screen->platform, match, settings);
    if (screen->renderer == NULL) {
        return false;
    }
    ViewDefinition view = chosenView(match, settings);
    cameraCreate(&screen->camera, &view, (float)match->map.width, (float)match->map.height);
    interfaceCreate(&screen->interface, screen->localPlayer);
    const SaveSection* saved = matchLoadedSection(match, INTERFACE_TAG);
    if (saved != NULL && !interfaceRestore(&screen->interface, &screen->camera, saved->version,
                                           saved->bytes, saved->size)) {
        fprintf(stderr, "phantom: the interface of the saved game is damaged and starts anew\n");
    }
    if (match->loaded) {
        interfaceShowNotice(&screen->interface, "Game loaded");
    }
    if (!platformUserFolder(match->definitions.title, screen->saveFolder,
                            sizeof screen->saveFolder)) {
        screen->saveFolder[0] = '\0';
    }
    /* The settings are read from, or first written into, the player's folder. */
    screen->playerSettings = settingsDefaults();
    char error[MATCH_ERROR_CAPACITY];
    if (screen->saveFolder[0] != '\0' &&
        !settingsLoad(screen->saveFolder, &screen->playerSettings, error, sizeof error)) {
        fprintf(stderr, "phantom: %s; the default settings are used\n", error);
    }
    keyBindingsResolve(&screen->keyBindings, INTERFACE_ACTIONS, INTERFACE_ACTION_COUNT,
                       &screen->playerSettings);
    screen->audio = startAudio(match, settings, &screen->playerSettings, screen->localPlayer);
    screen->missionMusic[0] = '\0';
    if (!startFog(match, screen)) {
        return false;
    }
    startMissionVideos(match, screen, &settings->content);
    return true;
}

/*
 * Runs the window. Each match gets a renderer of its own, because a quick
 * load may bring another map, while the window and the snapshots stay.
 */
/*
 * Hosts or joins a multiplayer game, holds the lobby in the window, and
 * starts the match once the host starts the game, or returns NULL when
 * the player leaves the lobby.
 */
static Match* startMultiplayer(Screen* screen, const Settings* settings,
                               MultiplayerSession* session) {
    char error[MATCH_ERROR_CAPACITY];
    const MatchSettings* match = &settings->match;
    bool connected =
        settings->hostPort != 0
            ? multiplayerHost(session, match->gameFolder, gameCodeSimulation(match->code),
                              match->mods, match->mapName, settings->hostPort, settings->playerName,
                              error, sizeof error)
            : multiplayerJoin(session, match->gameFolder, gameCodeSimulation(match->code),
                              match->mods, settings->joinAddress, settings->playerName, error,
                              sizeof error);
    if (!connected) {
        fprintf(stderr, "phantom: %s\n", error);
        return NULL;
    }
    multiplayerSetFogOfWar(session, !match->fogDisabled);
    if (match->loadPath != NULL &&
        !multiplayerResume(session, match->loadPath, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        multiplayerClose(session);
        return NULL;
    }
    LobbySettings lobby = {match->gameFolder, match->mods, match->mapName,
                           settings->computerOpponent, match->seed};
    if (!lobbyScreenRun(screen->platform, session, &lobby)) {
        multiplayerClose(session);
        return NULL;
    }
    char statePath[PATH_CAPACITY];
    multiplayerFilePath(session, "start", statePath, sizeof statePath);
    multiplayerFilePath(session, "save", screen->multiplayerSavePath,
                        sizeof screen->multiplayerSavePath);
    multiplayerFilePath(session, "state", screen->multiplayerScratchPath,
                        sizeof screen->multiplayerScratchPath);
    MatchSettings started;
    bool prepared =
        multiplayerMatchSettings(&session->client, match->gameFolder, statePath, &started);
    started.code = match->code;
    started.mods = match->mods;
    Match* game = prepared ? startMatch(&started) : NULL;
    if (game == NULL) {
        multiplayerClose(session);
        return NULL;
    }
    screen->session = session;
    screen->localPlayer = session->client.slot;
    return game;
}

/*
 * Plays the matches that the settings start, one after another while the
 * player loads saved games in them, in the window of the screen. It
 * returns false when a match could not start or a recording could not be
 * written; the screen says how the last match ended.
 */
/*
 * Forgets what the screen kept of the matches played before, as the
 * window lives on from match to match: the player whose eyes a replay or
 * a multiplayer slot chose, the videos seen, the network's notices, a
 * stalled game and the chat, whose lines a new session counts from zero.
 * A quick load within the matches keeps them, as it goes on with the same
 * game.
 */
static void forgetEarlierMatches(Screen* screen) {
    screen->localPlayer = LOCAL_PLAYER;
    screen->seenCutsceneTick = 0;
    screen->seenPanelVideoTick = 0;
    screen->seenCutscene[0] = '\0';
    screen->seenPanelVideo[0] = '\0';
    screen->replacementsShown = 0;
    screen->savesShown = 0;
    screen->desyncShown = false;
    screen->lostShown = false;
    screen->stalled = false;
    screen->waitingShown = false;
    screen->chat = (ChatPanel){0};
}

static bool playMatches(Screen* screen, const Settings* settings) {
    screen->leave = false;
    screen->continueCampaign = false;
    screen->missionDecided = false;
    forgetEarlierMatches(screen);
    MultiplayerSession session = {0};
    bool multiplayer = settings->hostPort != 0 || settings->joinAddress != NULL;
    Match* match =
        multiplayer ? startMultiplayer(screen, settings, &session) : startMatch(&settings->match);
    if (match == NULL) {
        return false;
    }
    bool ready = true;
    bool written = true;
    /* The video of the command line plays once, before the first match. */
    const char* videoPath = settings->videoPath;
    while (match != NULL) {
        Match* next = NULL;
        if (ready && beginScreen(match, screen, settings)) {
            if (videoPath != NULL) {
                startCommandLineVideo(screen, videoPath);
                videoPath = NULL;
            }
            next = runMainLoop(match, screen, settings);
        } else {
            ready = false;
        }
        /* The renderer's textures and buffers belong to the platform's device, so it goes first. */
        if (screen->renderer != NULL) {
            rendererDestroy(screen->renderer);
            screen->renderer = NULL;
        }
        free(screen->visibilityCells);
        screen->visibilityCells = NULL;
        screen->showsFog = false;
        stopVideo(screen, &screen->cutscene);
        stopVideo(screen, &screen->panelVideo);
        gameAudioDestroy(screen->audio);
        screen->audio = NULL;
        written &= endMatch(match);
        match = next;
    }
    if (screen->session != NULL) {
        multiplayerClose(screen->session);
        screen->session = NULL;
    }
    return ready && written;
}

/* The game's opponents for skirmishes: its own in C, then the mods', or the default one. */
static void listOpponents(const Settings* settings, FrontEndSetup* setup) {
    const GameCode* code = settings->match.code;
    for (uint32_t number = 0; code != NULL && number < code->opponentCount &&
                              setup->opponentCount < FRONT_END_MAX_OPPONENT_NAMES;
         number++) {
        setup->opponentNames[setup->opponentCount++] = code->opponents[number].name;
    }
    const ModSet* mods = settings->match.mods;
    for (uint32_t number = 0; mods != NULL && number < mods->count; number++) {
        const Mod* mod = &mods->mods[number];
        for (uint32_t opponent = 0;
             opponent < mod->opponentCount && setup->opponentCount < FRONT_END_MAX_OPPONENT_NAMES;
             opponent++) {
            setup->opponentNames[setup->opponentCount++] = mod->opponents[opponent];
        }
    }
    if (setup->opponentCount == 0) {
        setup->opponentNames[setup->opponentCount++] = settings->computerOpponent;
    }
}

/* Everything the front end shows that lives as long as the run. */
typedef struct FrontEndState {
    GameDefinitions definitions;
    char saveFolder[PATH_CAPACITY];
    GameSettings playerSettings;
    KeyBindings keyBindings;
    CampaignList campaigns;
} FrontEndState;

/*
 * Reads what the front end needs: the game's definitions, the player's
 * folder, settings and keys. It returns false when the definitions cannot
 * be read.
 */
static bool loadFrontEndState(const Settings* settings, FrontEndState* state) {
    char error[MATCH_ERROR_CAPACITY];
    if (!definitionsLoadForGame(settings->match.gameFolder,
                                gameCodeSimulation(settings->match.code), settings->match.mods,
                                &state->definitions, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    if (!platformUserFolder(state->definitions.title, state->saveFolder,
                            sizeof state->saveFolder)) {
        state->saveFolder[0] = '\0';
    }
    state->playerSettings = settingsDefaults();
    if (state->saveFolder[0] != '\0' &&
        !settingsLoad(state->saveFolder, &state->playerSettings, error, sizeof error)) {
        fprintf(stderr, "phantom: %s; the default settings are used\n", error);
    }
    keyBindingsResolve(&state->keyBindings, INTERFACE_ACTIONS, INTERFACE_ACTION_COUNT,
                       &state->playerSettings);
    return true;
}

/*
 * Plays the game's intro video, which game.lua names, before the menus,
 * with the player's volumes, language and keys. It returns false when the
 * window was closed while it played; a game without an intro, or whose
 * intro cannot be played, goes on to the menus.
 */
static bool playIntro(Screen* screen, const Settings* settings, FrontEndState* state) {
    if (!loadFrontEndState(settings, state) || state->definitions.introVideo[0] == '\0') {
        return true;
    }
    const char* name = state->definitions.introVideo;
    char file[PATH_CAPACITY];
    snprintf(file, sizeof file, "videos/%s.webm", name);
    char stem[PATH_CAPACITY * 2];
    snprintf(stem, sizeof stem, "%s/videos/%s", contentFolderOf(&settings->content, file), name);
    char videoPath[PATH_CAPACITY * 2 + 8];
    snprintf(videoPath, sizeof videoPath, "%s.webm", stem);
    char subtitlePath[PATH_CAPACITY];
    chooseSubtitles(stem, state->playerSettings.language, subtitlePath);
    ScreenRenderer* renderer =
        screenRendererCreate(screen->platform, state->definitions.fonts, &settings->content);
    if (renderer == NULL) {
        return true;
    }
    VideoScreenSettings video = {
        .videoPath = videoPath,
        .subtitlePath = subtitlePath,
        .masterVolume = state->playerSettings.volumes[SETTINGS_VOLUME_MASTER],
        .videoVolume = state->playerSettings.volumes[SETTINGS_VOLUME_VIDEO],
        .keys = {interfaceKey(&state->keyBindings, INTERFACE_ACTION_SKIP),
                 interfaceKey(&state->keyBindings, INTERFACE_ACTION_SCROLL_LEFT),
                 interfaceKey(&state->keyBindings, INTERFACE_ACTION_SCROLL_RIGHT)},
        .withSound = true,
    };
    VideoScreenEnd end = videoScreenPlay(screen->platform, renderer, &video);
    screenRendererDestroy(renderer);
    return end != VIDEO_SCREEN_CLOSED;
}

/*
 * Shows the front end and writes what the player chose. It returns false
 * when the game's definitions cannot be read, which the menus need.
 */
static bool runFrontEnd(Screen* screen, const Settings* settings, FrontEndState* state,
                        FrontEndResult* result) {
    if (!loadFrontEndState(settings, state)) {
        return false;
    }
    campaignList(&settings->content, &state->campaigns);
    FrontEndSetup setup = {
        .platform = screen->platform,
        .definitions = &state->definitions,
        .gameFolder = settings->match.gameFolder,
        .content = &settings->content,
        .saveFolder = state->saveFolder,
        .settings = &state->playerSettings,
        .keys = &state->keyBindings,
        .campaignCount = state->campaigns.count,
    };
    for (uint32_t number = 0; number < state->campaigns.count; number++) {
        setup.campaignNames[number] = state->campaigns.names[number];
        setup.campaignTitles[number] = state->campaigns.titles[number];
    }
    listOpponents(settings, &setup);
    frontEndRun(&setup, result);
    return true;
}

/*
 * Plays a campaign from the player's progress: each mission in turn, as
 * long as the player goes on from the end of the last one, writing the
 * progress after every mission that ended.
 */
static bool playCampaign(Screen* screen, const Settings* settings, const FrontEndState* state,
                         const char* name) {
    static Campaign campaign;
    char error[MATCH_ERROR_CAPACITY];
    if (!campaignLoad(&settings->content, name, &campaign, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    CampaignProgress progress;
    campaignProgressLoad(&campaign, state->saveFolder, &progress);
    if (progress.current[0] == '\0') {
        snprintf(progress.current, sizeof progress.current, "%s", campaign.start);
    }
    bool played = true;
    screen->inCampaign = true;
    do {
        Settings mission = *settings;
        mission.match.mapName = NULL;
        mission.match.missionName = progress.current;
        mission.match.opponentCount = 0;
        played = playMatches(screen, &mission);
        if (screen->missionDecided) {
            campaignAdvance(&campaign, &progress, screen->missionWon);
            campaignProgressWrite(&campaign, state->saveFolder, &progress);
        }
    } while (played && screen->continueCampaign && progress.current[0] != '\0' && !screen->quit);
    screen->inCampaign = false;
    return played;
}

/* Turns the front end's choice into the settings of a run. */
static Settings chosenSettings(const Settings* settings, const FrontEndResult* result) {
    Settings chosen = *settings;
    chosen.startChosen = true;
    if (result->choice == FRONT_END_PLAY) {
        chosen.match = result->match;
        chosen.match.code = settings->match.code;
        chosen.match.mods = settings->match.mods;
    } else if (result->choice == FRONT_END_HOST || result->choice == FRONT_END_JOIN) {
        chosen.hostPort = result->choice == FRONT_END_HOST ? result->port : 0;
        chosen.joinAddress = result->choice == FRONT_END_JOIN ? result->address : NULL;
        chosen.playerName = result->playerName;
    }
    return chosen;
}

/*
 * Runs the game in a window: the matches that the command line chose, or
 * the front end's menus and whatever the player chooses in them, back to
 * the menus after every match until the player quits.
 */
static int runWindowed(const Settings* settings) {
    Screen screen = {0};
    screen.previous = malloc(sizeof(WorldSnapshot));
    screen.current = malloc(sizeof(WorldSnapshot));
    screen.platform = platformCreate(settings->gameName, 1280, 720);
    bool ready = screen.previous != NULL && screen.current != NULL && screen.platform != NULL;
    bool played = ready;
    bool menus = ready && !settings->startChosen;
    if (ready && settings->startChosen) {
        played = playMatches(&screen, settings);
        menus = played && screen.leave && !screen.quit;
    }
    static FrontEndState state;
    /* The intro plays once per start, before the first menu. */
    if (menus && !settings->skipIntro && !playIntro(&screen, settings, &state)) {
        screen.quit = true;
    }
    while (menus && !screen.quit) {
        static FrontEndResult result;
        if (!runFrontEnd(&screen, settings, &state, &result) || result.choice == FRONT_END_QUIT) {
            break;
        }
        Settings chosen = chosenSettings(settings, &result);
        bool ended = result.choice == FRONT_END_CAMPAIGN
                         ? playCampaign(&screen, &chosen, &state, result.campaign)
                         : playMatches(&screen, &chosen);
        if (!ended) {
            fprintf(stderr, "phantom: the game could not be played; back to the menus\n");
        }
    }
    if (screen.platform != NULL) {
        platformDestroy(screen.platform);
    }
    free(screen.previous);
    free(screen.current);
    return ready && played ? EXIT_SUCCESS : EXIT_FAILURE;
}

/* A headless multiplayer game needs an autopilot to play the local player. */
static int runHeadlessMultiplayer(const Settings* settings) {
    if (!settings->autopiloted) {
        fprintf(stderr, "phantom: a headless multiplayer game needs --autopilot\n");
        return EXIT_FAILURE;
    }
    HeadlessMultiplayerSettings multiplayer = {
        .gameFolder = settings->match.gameFolder,
        .code = settings->match.code,
        .mods = settings->match.mods,
        .mapName = settings->match.mapName,
        .hostPort = settings->hostPort,
        .joinAddress = settings->joinAddress,
        .playerName = settings->playerName,
        .seed = settings->match.seed,
        .tickLimit = settings->tickLimit != 0 ? settings->tickLimit : DEFAULT_HEADLESS_TICKS,
        .autopilot = settings->autopilot,
        .fogOfWar = !settings->match.fogDisabled,
        .loadPath = settings->match.loadPath,
        .savePath = settings->savePath,
        .saveTick = settings->saveTick,
        .replacement = {.difficulty = OPPONENT_NORMAL},
    };
    snprintf(multiplayer.replacement.script, sizeof multiplayer.replacement.script, "%s",
             settings->computerOpponent);
    return headlessMultiplayerRun(&multiplayer) ? EXIT_SUCCESS : EXIT_FAILURE;
}

/*
 * Runs the program as the dedicated server of one game on the map, with
 * the computer opponents of the command line, as dedicatedServer.h
 * describes.
 */
static int runServer(const Settings* settings) {
    DedicatedServerSettings server = {
        .gameFolder = settings->match.gameFolder,
        .code = settings->match.code,
        .mods = settings->match.mods,
        .mapName = settings->match.mapName,
        .port = settings->serverPort,
        .seed = settings->match.seed,
        .fogOfWar = !settings->match.fogDisabled,
        .opponentCount = settings->match.opponentCount,
    };
    memcpy(server.opponents, settings->match.opponents, sizeof server.opponents);
    return dedicatedServerRun(&server) ? EXIT_SUCCESS : EXIT_FAILURE;
}

/*
 * Loads the mods of the command line, unpacking .phm files into the
 * player's folder for the game, and allowing the parts the game opens.
 */
static bool loadMods(const ApplicationGame* game, Settings* settings, ModSet* mods) {
    if (settings->modCount == 0) {
        return true;
    }
    char folder[PATH_CAPACITY];
    if (!platformUserFolder(game->name, folder, sizeof folder)) {
        return false;
    }
    char unpackFolder[PATH_CAPACITY + 8];
    snprintf(unpackFolder, sizeof unpackFolder, "%smods", folder);
    char error[MATCH_ERROR_CAPACITY];
    if (!modsLoad(mods, settings->modPaths, settings->modCount, unpackFolder, game->code.modding,
                  error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    for (uint32_t number = 0; number < mods->count; number++) {
        fprintf(stderr, "phantom: mod %s %s\n", mods->mods[number].name,
                mods->mods[number].version);
    }
    settings->match.mods = mods;
    return true;
}

int applicationRun(const ApplicationGame* game, int argumentCount, char** arguments) {
    Settings settings;
    if (!parseSettings(game, argumentCount, arguments, &settings)) {
        printUsage(argumentCount > 0 ? arguments[0] : game->name);
        return EXIT_FAILURE;
    }
    /* The mods are large and live for the whole run. */
    static ModSet mods;
    if (!loadMods(game, &settings, &mods)) {
        return EXIT_FAILURE;
    }
    settings.content = modsContent(settings.match.mods, settings.match.gameFolder);
    bool multiplayer = settings.hostPort != 0 || settings.joinAddress != NULL;
    if (settings.serverPort != 0 && multiplayer) {
        fprintf(stderr, "phantom: a dedicated server neither hosts nor joins as a player\n");
        return EXIT_FAILURE;
    }
    if (settings.serverPort != 0) {
        return runServer(&settings);
    }
    if (settings.headless && multiplayer) {
        return runHeadlessMultiplayer(&settings);
    }
    return settings.headless ? runHeadless(&settings) : runWindowed(&settings);
}
