#pragma once

#include "engine/data/content.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Campaigns: missions played one after another, as decision 60 of the
 * project decides. A campaign is a Lua table in campaigns/<name>.lua of
 * the game or of a mod, found through the content folders:
 *
 *   campaign = {
 *       title = "The Ridge",
 *       start = "foothold",
 *       missions = {
 *           { map = "foothold", won = "outpost" },          -- won leads on
 *           { map = "outpost", won = "summit", lost = "retreat" },
 *           { map = "retreat", won = "outpost" },
 *           { map = "summit" },                             -- no won: the end
 *       },
 *   }
 *
 * Every map is played as a mission. Winning leads to the mission that won
 * names, or ends the campaign; losing leads to the one that lost names, or
 * plays the same mission again. The player's progress, the mission to play
 * next and the missions won, lies in the player's folder for the game.
 */

enum {
    CAMPAIGN_NAME_CAPACITY = 64,
    CAMPAIGN_MAX_MISSIONS = 64,
    CAMPAIGN_MAX_LISTED = 16,
};

typedef struct CampaignMission {
    char map[CAMPAIGN_NAME_CAPACITY];
    /* The missions that winning and losing lead to, or empty. */
    char won[CAMPAIGN_NAME_CAPACITY];
    char lost[CAMPAIGN_NAME_CAPACITY];
} CampaignMission;

typedef struct Campaign {
    char name[CAMPAIGN_NAME_CAPACITY];
    char title[CAMPAIGN_NAME_CAPACITY];
    char start[CAMPAIGN_NAME_CAPACITY];
    uint32_t missionCount;
    CampaignMission missions[CAMPAIGN_MAX_MISSIONS];
} Campaign;

/* Where a player stands in a campaign. */
typedef struct CampaignProgress {
    /* The mission to play next, or empty once the campaign is finished. */
    char current[CAMPAIGN_NAME_CAPACITY];
    uint32_t wonCount;
    char won[CAMPAIGN_MAX_MISSIONS][CAMPAIGN_NAME_CAPACITY];
} CampaignProgress;

/* The campaigns that the content folders hold, by name and title, the names sorted. */
typedef struct CampaignList {
    uint32_t count;
    char names[CAMPAIGN_MAX_LISTED][CAMPAIGN_NAME_CAPACITY];
    char titles[CAMPAIGN_MAX_LISTED][CAMPAIGN_NAME_CAPACITY];
} CampaignList;

/* Lists the campaigns of every content folder; a mod's replaces the game's of the name. */
void campaignList(const ContentFolders* content, CampaignList* list);

/*
 * Loads the campaign of the name. It checks that the start and every
 * mission that won and lost name are missions of the campaign, and
 * returns false with the reason otherwise.
 */
bool campaignLoad(const ContentFolders* content, const char* name, Campaign* campaign, char* error,
                  size_t errorCapacity);

/* Returns the campaign's mission of the map, or NULL. */
const CampaignMission* campaignMission(const Campaign* campaign, const char* map);

/*
 * Reads the player's progress in the campaign from the folder, ending in
 * a separator; a campaign never played starts at its start.
 */
void campaignProgressLoad(const Campaign* campaign, const char* folder, CampaignProgress* progress);

/* Writes the progress into the folder. It returns false when the file cannot be written. */
bool campaignProgressWrite(const Campaign* campaign, const char* folder,
                           const CampaignProgress* progress);

/*
 * Moves the progress past the current mission, which the player won or
 * lost: to the mission that it names, to the end, or, after a defeat
 * without a lost mission, to the same mission again.
 */
void campaignAdvance(const Campaign* campaign, CampaignProgress* progress, bool won);
