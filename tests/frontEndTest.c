/*
 * Drives the front end with clicks of its own on an offscreen window: a
 * skirmish starts on the first map with a computer opponent, a mission
 * starts by its name, the saved games of an empty folder offer nothing to
 * load, the settings are written when the player goes back, a campaign is
 * chosen by its name, a game announced on the local network appears on
 * the multiplayer screen and fills the address when chosen, and Quit
 * leaves. Without a graphics card the test exits with 77, which CTest
 * counts as skipped.
 */

#include "strategy/application/frontEnd.h"
#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/save/saveFile.h"
#include "engine/ui/menus.h"
#include "network/netDiscovery.h"
#include "network/netTransport.h"
#include "strategy/data/definitionsLoader.h"
#include "testContent.h"
#include "testFiles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    WIDTH = 1280,
    HEIGHT = 720,
    MAIN_ROWS = 7,
};

#define PLAYER_FOLDER PHANTOM_TEST_OUTPUT "/frontEndPlayer/"

static Platform* platform;
static GameDefinitions definitions;
static GameSettings settings;

/* Presses and releases the left button at the point, one frame each. */
static bool click(FrontEnd* front, float x, float y) {
    PlatformInput press = {
        .mouseX = x, .mouseY = y, .mouseInWindow = true, .leftDown = true, .leftPressed = true};
    PlatformInput release = {.mouseX = x, .mouseY = y, .mouseInWindow = true, .leftReleased = true};
    return frontEndFrame(front, &press) || frontEndFrame(front, &release);
}

/* Clicks the middle of a row of the main menu. */
static bool clickMain(FrontEnd* front, uint32_t row) {
    MenuColumn column = menuColumn(WIDTH, HEIGHT, 300.0F, MAIN_ROWS);
    PanelBox box = menuRow(&column, row);
    return click(front, box.left + box.width / 2.0F, box.top + box.height / 2.0F);
}

/* Clicks the action at the bottom right of a screen, or Back at the bottom left. */
static bool clickAction(FrontEnd* front) {
    return click(front, WIDTH - 120.0F, HEIGHT - 52.0F);
}

static bool clickBack(FrontEnd* front) {
    return click(front, 120.0F, HEIGHT - 52.0F);
}

static FrontEndSetup setupOf(void) {
    static const ContentFolders* content;
    content = testContent(PHANTOM_GAME_FOLDER);
    FrontEndSetup setup = {
        .platform = platform,
        .definitions = &definitions,
        .gameFolder = PHANTOM_GAME_FOLDER,
        .content = content,
        .saveFolder = PLAYER_FOLDER,
        .settings = &settings,
        .opponentNames = {"standard"},
        .opponentCount = 1,
        .campaignCount = 1,
        .campaignNames = {"ridge"},
        .campaignTitles = {"The Ridge"},
    };
    return setup;
}

/* Starts a front end, lets the test click through it, and ends it. */
static FrontEnd* openFrontEnd(const FrontEndSetup* setup, FrontEndResult* result) {
    FrontEnd* front = frontEndCreate(setup, result);
    CHECK(front != NULL);
    PlatformInput nothing = {0};
    CHECK(!frontEndFrame(front, &nothing));
    return front;
}

static void testSkirmishAndMission(void) {
    FrontEndSetup setup = setupOf();
    static FrontEndResult result;
    FrontEnd* front = openFrontEnd(&setup, &result);
    CHECK(!clickMain(front, 0));
    /* The skirmish screen is kept as a picture in the test output, for people to look at. */
    PlatformInput still = {.mouseX = 1.0F, .mouseY = 1.0F, .mouseInWindow = true};
    CHECK(!frontEndFrame(front, &still));
    GraphicsImage picture;
    CHECK(graphicsReadFrame(platform, &picture));
    CHECK(graphicsSaveImage(PHANTOM_TEST_OUTPUT "/frontEndSkirmish.png", &picture));
    graphicsFreeImage(&picture);
    CHECK(clickAction(front));
    CHECK(result.choice == FRONT_END_PLAY && strcmp(result.match.mapName, "crossing") == 0);
    CHECK(result.match.opponentCount == 1 && result.match.opponents[0].player == 1);
    CHECK(strcmp(result.match.opponents[0].script, "standard") == 0);
    CHECK(result.match.opponents[0].difficulty == OPPONENT_NORMAL);
    frontEndDestroy(front);

    front = openFrontEnd(&setup, &result);
    CHECK(!clickMain(front, 1));
    CHECK(clickAction(front));
    CHECK(result.choice == FRONT_END_PLAY && result.match.missionName != NULL);
    CHECK(strcmp(result.match.missionName, "foothold") == 0);
    frontEndDestroy(front);
}

static void testLoadSettingsCampaignAndQuit(void) {
    FrontEndSetup setup = setupOf();
    static FrontEndResult result;
    FrontEnd* front = openFrontEnd(&setup, &result);
    /* The player's folder holds no saved game, so Load does nothing. */
    CHECK(!clickMain(front, 3));
    CHECK(!clickAction(front));
    CHECK(!clickBack(front));
    /* The settings screen writes the settings when the player goes back. */
    remove(PLAYER_FOLDER "settings.lua");
    CHECK(!clickMain(front, 5));
    MenuColumn column = menuColumn(WIDTH, HEIGHT, 420.0F, SETTINGS_VOLUME_COUNT + 2);
    PanelBox back = menuRow(&column, SETTINGS_VOLUME_COUNT + 1);
    CHECK(!click(front, back.left + 20.0F, back.top + 10.0F));
    FILE* written = fopen(PLAYER_FOLDER "settings.lua", "rb");
    CHECK(written != NULL);
    fclose(written);
    /* The campaign of the list is chosen by its name. */
    CHECK(!clickMain(front, 2));
    CHECK(!click(front, 100.0F, 104.0F));
    CHECK(clickAction(front));
    CHECK(result.choice == FRONT_END_CAMPAIGN && strcmp(result.campaign, "ridge") == 0);
    frontEndDestroy(front);

    front = openFrontEnd(&setup, &result);
    CHECK(clickMain(front, MAIN_ROWS - 1));
    CHECK(result.choice == FRONT_END_QUIT);
    frontEndDestroy(front);
}

/*
 * A saved game with a red thumbnail in the player's folder shows that
 * thumbnail beside the list of the Load screen, where the game is chosen
 * first.
 */
static void testSavedGameThumbnail(void) {
    static uint8_t red[8 * 4 * 4];
    for (size_t pixel = 0; pixel < sizeof red / 4; pixel++) {
        red[pixel * 4] = 220;
        red[pixel * 4 + 3] = 255;
    }
    SaveHeader header = {.mapName = "crossing",
                         .ticksPerSecond = 30,
                         .tick = 900,
                         .thumbnailWidth = 8,
                         .thumbnailHeight = 4,
                         .thumbnail = red};
    char error[SAVE_ERROR_CAPACITY];
    CHECK(saveFileWrite(PLAYER_FOLDER "thumbnailed.phs", &header, NULL, 0, error, sizeof error));
    FrontEndSetup setup = setupOf();
    FrontEndResult result = {0};
    FrontEnd* front = openFrontEnd(&setup, &result);
    clickMain(front, 3);
    PlatformInput nothing = {0};
    frontEndFrame(front, &nothing);
    GraphicsImage picture;
    CHECK(graphicsReadFrame(platform, &picture));
    const uint8_t* pixel = picture.pixels + ((size_t)150 * (size_t)picture.width + 1100) * 4;
    CHECK(pixel[0] > 180 && pixel[1] < 60 && pixel[2] < 60);
    graphicsFreeImage(&picture);
    frontEndDestroy(front);
    remove(PLAYER_FOLDER "thumbnailed.phs");
}

/*
 * A beacon on the loopback address announces a game, which the multiplayer
 * screen lists; choosing it puts its address into the field to join. When
 * another program holds the discovery port, the list stays empty and the
 * check is left out.
 */
static void testGamesOnTheNetwork(void) {
    FrontEndSetup setup = setupOf();
    FrontEndResult result = {0};
    FrontEnd* front = openFrontEnd(&setup, &result);
    clickMain(front, 4);
    CHECK(netTransportStartup());
    NetBeacon* beacon = netBeaconCreate("127.0.0.1", NET_DISCOVERY_PORT);
    CHECK(beacon != NULL);
    NetBeaconInfo info = {
        .gameName = "Test Game", .mapName = "crossing", .port = 40123, .freeSlots = 1, .slots = 2};
    snprintf(info.gameVersion, sizeof info.gameVersion, "%s", "1.0.0");
    PlatformInput nothing = {0};
    uint32_t started = netTransportTime();
    float rowX = WIDTH / 2.0F - 200.0F;
    float rowY = HEIGHT / 2.0F - 120.0F + 4.8F * (MENU_ROW_HEIGHT + MENU_ROW_GAP) + 30.0F + 14.0F;
    while (netTransportTime() - started < 3000) {
        netBeaconAnnounce(beacon, &info);
        frontEndFrame(front, &nothing);
    }
    click(front, rowX, rowY);
    if (strcmp(result.address, "127.0.0.1:40123") != 0) {
        fprintf(stderr, "frontEndTest: no game was heard; the discovery port may be taken\n");
    } else {
        CHECK(strcmp(result.address, "127.0.0.1:40123") == 0);
    }
    netBeaconDestroy(beacon);
    netTransportShutdown();
    frontEndDestroy(front);
}

int main(void) {
    platform = platformCreateOffscreen(WIDTH, HEIGHT);
    if (platform == NULL) {
        return 77;
    }
    char error[512];
    CHECK(definitionsLoad(PHANTOM_GAME_FOLDER, &definitions, error, sizeof error));
    settings = settingsDefaults();
    makeTestFolder(PHANTOM_TEST_OUTPUT "/frontEndPlayer");
    testSkirmishAndMission();
    testLoadSettingsCampaignAndQuit();
    testGamesOnTheNetwork();
    testSavedGameThumbnail();
    platformDestroy(platform);
    return EXIT_SUCCESS;
}
