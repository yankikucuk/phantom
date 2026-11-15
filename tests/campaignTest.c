/*
 * Tests campaigns: the test game's campaign is listed and loaded, a
 * campaign that leads nowhere is refused, and the player's progress moves
 * on through victories and defeats and goes through its file.
 */

#include "strategy/data/campaign.h"
#include "check.h"
#include "testContent.h"
#include "testFiles.h"

#include <stdlib.h>
#include <string.h>

static void testListAndLoad(void) {
    CampaignList list;
    campaignList(testContent(PHANTOM_GAME_FOLDER), &list);
    CHECK(list.count == 1 && strcmp(list.names[0], "ridge") == 0);
    CHECK(strcmp(list.titles[0], "The Ridge") == 0);
    static Campaign campaign;
    char error[256];
    CHECK(campaignLoad(testContent(PHANTOM_GAME_FOLDER), "ridge", &campaign, error, sizeof error));
    CHECK(campaign.missionCount == 2 && strcmp(campaign.start, "foothold") == 0);
    CHECK(campaignMission(&campaign, "outpost") != NULL);
    CHECK(!campaignLoad(testContent(PHANTOM_FIXTURE_FOLDER "/campaigns"), "broken", &campaign,
                        error, sizeof error));
    CHECK(strstr(error, "leads to nowhere") != NULL);
    CHECK(!campaignLoad(testContent(PHANTOM_GAME_FOLDER), "../ridge", &campaign, error,
                        sizeof error));
}

static void testProgress(void) {
    static Campaign campaign;
    char error[256];
    CHECK(campaignLoad(testContent(PHANTOM_GAME_FOLDER), "ridge", &campaign, error, sizeof error));
    const char* folder = PHANTOM_TEST_OUTPUT "/campaignPlayer/";
    makeTestFolder(PHANTOM_TEST_OUTPUT "/campaignPlayer");
    remove(PHANTOM_TEST_OUTPUT "/campaignPlayer/campaign-ridge.lua");
    CampaignProgress progress;
    campaignProgressLoad(&campaign, folder, &progress);
    CHECK(strcmp(progress.current, "foothold") == 0 && progress.wonCount == 0);
    campaignAdvance(&campaign, &progress, false);
    CHECK(strcmp(progress.current, "foothold") == 0);
    campaignAdvance(&campaign, &progress, true);
    CHECK(strcmp(progress.current, "outpost") == 0 && progress.wonCount == 1);
    CHECK(campaignProgressWrite(&campaign, folder, &progress));
    CampaignProgress read;
    campaignProgressLoad(&campaign, folder, &read);
    CHECK(strcmp(read.current, "outpost") == 0 && read.wonCount == 1);
    CHECK(strcmp(read.won[0], "foothold") == 0);
    campaignAdvance(&campaign, &read, false);
    CHECK(strcmp(read.current, "foothold") == 0);
    campaignAdvance(&campaign, &read, true);
    campaignAdvance(&campaign, &read, true);
    CHECK(read.current[0] == 0 && read.wonCount == 2);
}

int main(void) {
    testListAndLoad();
    testProgress();
    return EXIT_SUCCESS;
}
