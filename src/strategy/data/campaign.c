#include "strategy/data/campaign.h"

#include "engine/data/loader.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PATH_CAPACITY = 1024,
};

static bool isPlainName(const char* name) {
    size_t length = strlen(name);
    if (length == 0 || length >= CAMPAIGN_NAME_CAPACITY) {
        return false;
    }
    for (const char* letter = name; *letter != '\0'; letter++) {
        bool plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                     (*letter >= '0' && *letter <= '9');
        if (!plain) {
            return false;
        }
    }
    return true;
}

/* Reads the title of the campaign of the name, or returns false when it cannot be read. */
static bool readTitle(const ContentFolders* content, const char* name, char* title) {
    Campaign* campaign = malloc(sizeof *campaign);
    char error[256];
    bool read = campaign != NULL && campaignLoad(content, name, campaign, error, sizeof error);
    if (read) {
        snprintf(title, CAMPAIGN_NAME_CAPACITY, "%s", campaign->title);
    } else if (campaign != NULL) {
        fprintf(stderr, "phantom: the campaign %s is left out: %s\n", name, error);
    }
    free(campaign);
    return read;
}

static bool listed(const CampaignList* list, const char* name) {
    for (uint32_t number = 0; number < list->count; number++) {
        if (strcmp(list->names[number], name) == 0) {
            return true;
        }
    }
    return false;
}

void campaignList(const ContentFolders* content, CampaignList* list) {
    *list = (CampaignList){0};
    for (uint32_t folder = content->count; folder > 0; folder--) {
        char path[PATH_CAPACITY];
        snprintf(path, sizeof path, "%s/campaigns", content->folders[folder - 1]);
        DIR* directory = opendir(path);
        if (directory == NULL) {
            continue;
        }
        for (struct dirent* entry = readdir(directory);
             entry != NULL && list->count < CAMPAIGN_MAX_LISTED; entry = readdir(directory)) {
            char name[CAMPAIGN_NAME_CAPACITY];
            size_t length = strlen(entry->d_name);
            if (length < 5 || length >= sizeof name ||
                strcmp(entry->d_name + length - 4, ".lua") != 0) {
                continue;
            }
            snprintf(name, sizeof name, "%.*s", (int)(length - 4), entry->d_name);
            if (isPlainName(name) && !listed(list, name) &&
                readTitle(content, name, list->titles[list->count])) {
                snprintf(list->names[list->count], CAMPAIGN_NAME_CAPACITY, "%s", name);
                list->count++;
            }
        }
        closedir(directory);
    }
}

/* Reads one mission of the campaign's list, the table on the top of the loader. */
static bool readMission(Loader* loader, uint32_t position, CampaignMission* mission) {
    char place[64];
    snprintf(place, sizeof place, "campaign mission %u", position);
    *mission = (CampaignMission){0};
    return loaderText(loader, place, "map", mission->map, sizeof mission->map) &&
           loaderOptionalText(loader, place, "won", mission->won, sizeof mission->won) &&
           loaderOptionalText(loader, place, "lost", mission->lost, sizeof mission->lost);
}

static bool readMissions(Loader* loader, Campaign* campaign) {
    if (!loaderOpenTable(loader, "campaign", "missions")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid =
        (count > 0 && count <= CAMPAIGN_MAX_MISSIONS) ||
        loaderFail(loader, "campaign: missions holds from 1 to %d missions", CAMPAIGN_MAX_MISSIONS);
    for (uint32_t position = 1; valid && position <= count; position++) {
        valid = scriptOpenElement(loader->script, position) ||
                loaderFail(loader, "campaign: missions[%u] must be a table", position);
        if (valid) {
            valid = readMission(loader, position, &campaign->missions[campaign->missionCount]);
            campaign->missionCount += valid;
            scriptClose(loader->script);
        }
    }
    scriptClose(loader->script);
    return valid;
}

/* Checks that every name of the campaign leads to one of its missions. */
static bool checkLinks(const Campaign* campaign, char* error, size_t errorCapacity) {
    if (campaignMission(campaign, campaign->start) == NULL) {
        snprintf(error, errorCapacity, "campaign %s: the start %s is none of its missions",
                 campaign->name, campaign->start);
        return false;
    }
    for (uint32_t number = 0; number < campaign->missionCount; number++) {
        const CampaignMission* mission = &campaign->missions[number];
        const char* links[] = {mission->won, mission->lost};
        for (size_t link = 0; link < 2; link++) {
            if (links[link][0] != '\0' && campaignMission(campaign, links[link]) == NULL) {
                snprintf(error, errorCapacity,
                         "campaign %s: %s leads to %s, which is none of its missions",
                         campaign->name, mission->map, links[link]);
                return false;
            }
        }
    }
    return true;
}

bool campaignLoad(const ContentFolders* content, const char* name, Campaign* campaign, char* error,
                  size_t errorCapacity) {
    *campaign = (Campaign){0};
    if (!isPlainName(name)) {
        snprintf(error, errorCapacity, "the campaign name %s must be letters and digits", name);
        return false;
    }
    snprintf(campaign->name, sizeof campaign->name, "%s", name);
    char file[PATH_CAPACITY];
    snprintf(file, sizeof file, "campaigns/%s.lua", name);
    Loader loader;
    bool loaded =
        loaderBegin(&loader, error, errorCapacity) &&
        loaderRun(&loader, contentFolderOf(content, file), file) &&
        loaderOpenGlobal(&loader, "campaign") &&
        loaderText(&loader, "campaign", "title", campaign->title, sizeof campaign->title) &&
        loaderText(&loader, "campaign", "start", campaign->start, sizeof campaign->start) &&
        readMissions(&loader, campaign);
    loaderEnd(&loader);
    return loaded && checkLinks(campaign, error, errorCapacity);
}

const CampaignMission* campaignMission(const Campaign* campaign, const char* map) {
    for (uint32_t number = 0; number < campaign->missionCount; number++) {
        if (strcmp(campaign->missions[number].map, map) == 0) {
            return &campaign->missions[number];
        }
    }
    return NULL;
}

static void progressPath(const Campaign* campaign, const char* folder, char* path) {
    snprintf(path, PATH_CAPACITY, "%scampaign-%s.lua", folder, campaign->name);
}

void campaignProgressLoad(const Campaign* campaign, const char* folder,
                          CampaignProgress* progress) {
    *progress = (CampaignProgress){0};
    snprintf(progress->current, sizeof progress->current, "%s", campaign->start);
    char path[PATH_CAPACITY];
    progressPath(campaign, folder, path);
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return;
    }
    fclose(file);
    char error[256];
    char fileName[PATH_CAPACITY];
    snprintf(fileName, sizeof fileName, "campaign-%s.lua", campaign->name);
    Loader loader;
    CampaignProgress read = {0};
    bool valid =
        loaderBegin(&loader, error, sizeof error) && loaderRun(&loader, folder, fileName) &&
        loaderOpenGlobal(&loader, "progress") &&
        loaderOptionalText(&loader, "progress", "current", read.current, sizeof read.current);
    if (valid && scriptHasField(loader.script, "won") &&
        loaderOpenTable(&loader, "progress", "won")) {
        uint32_t count = scriptLength(loader.script);
        for (uint32_t position = 1; position <= count && read.wonCount < CAMPAIGN_MAX_MISSIONS;
             position++) {
            if (scriptReadElementText(loader.script, position, read.won[read.wonCount],
                                      CAMPAIGN_NAME_CAPACITY) == SCRIPT_READ_FOUND) {
                read.wonCount++;
            }
        }
        scriptClose(loader.script);
    }
    loaderEnd(&loader);
    /* Progress that names no mission of the campaign any more starts the campaign anew. */
    bool fits = read.current[0] == '\0' || campaignMission(campaign, read.current) != NULL;
    if (valid && fits) {
        *progress = read;
    } else if (!valid) {
        fprintf(stderr, "phantom: %s; the campaign starts anew\n", error);
    }
}

bool campaignProgressWrite(const Campaign* campaign, const char* folder,
                           const CampaignProgress* progress) {
    char path[PATH_CAPACITY];
    progressPath(campaign, folder, path);
    FILE* file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    fprintf(file, "-- The player's progress in the campaign %s, which the game writes.\n",
            campaign->name);
    fprintf(file, "progress = {\n    current = \"%s\",\n    won = {", progress->current);
    for (uint32_t number = 0; number < progress->wonCount; number++) {
        fprintf(file, "%s\"%s\"", number > 0 ? ", " : " ", progress->won[number]);
    }
    fprintf(file, "%s},\n}\n", progress->wonCount > 0 ? " " : "");
    return fclose(file) == 0;
}

void campaignAdvance(const Campaign* campaign, CampaignProgress* progress, bool won) {
    const CampaignMission* mission = campaignMission(campaign, progress->current);
    if (mission == NULL) {
        progress->current[0] = '\0';
        return;
    }
    if (!won) {
        if (mission->lost[0] != '\0') {
            snprintf(progress->current, sizeof progress->current, "%s", mission->lost);
        }
        return;
    }
    bool known = false;
    for (uint32_t number = 0; number < progress->wonCount; number++) {
        known |= strcmp(progress->won[number], mission->map) == 0;
    }
    if (!known && progress->wonCount < CAMPAIGN_MAX_MISSIONS) {
        snprintf(progress->won[progress->wonCount++], CAMPAIGN_NAME_CAPACITY, "%s", mission->map);
    }
    snprintf(progress->current, sizeof progress->current, "%s", mission->won);
}
