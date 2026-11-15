#include "engine/terrain/propSet.h"

#include "engine/data/loader.h"

#include <stdio.h>
#include <string.h>

enum {
    PATH_CAPACITY = 1024,
    PLACE_CAPACITY = 48,
};

static bool readProp(Loader* loader, uint32_t position, PropDefinition* prop) {
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "prop %u", position);
    return loaderText(loader, place, "name", prop->name, sizeof prop->name) &&
           loaderText(loader, place, "sprite", prop->sprite, sizeof prop->sprite) &&
           loaderPositive(loader, place, "radius", &prop->radius);
}

static bool readProps(Loader* loader, PropSet* set) {
    if (!loaderOpenGlobal(loader, "props")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count <= PROP_SET_MAX_PROPS;
    if (!valid) {
        loaderFail(loader, "props: at most %d props may be listed", PROP_SET_MAX_PROPS);
    }
    for (uint32_t position = 1; position <= count && valid; position++) {
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "props: prop %u must be a table", position);
            break;
        }
        valid = readProp(loader, position, &set->props[position - 1]);
        scriptClose(loader->script);
        set->count = position;
        if (valid && propSetFind(set, set->props[position - 1].name) != (int32_t)position - 1) {
            valid = loaderFail(loader, "props: the prop %s is listed twice",
                               set->props[position - 1].name);
        }
    }
    scriptClose(loader->script);
    return valid;
}

bool propSetLoad(const ContentFolders* content, PropSet* set, char* error, size_t errorCapacity) {
    *set = (PropSet){0};
    const char* folder = contentFolderOf(content, "props.lua");
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/props.lua", folder);
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return true;
    }
    fclose(file);
    Loader loader;
    bool loaded = loaderBegin(&loader, error, errorCapacity) &&
                  loaderRun(&loader, folder, "props.lua") && readProps(&loader, set);
    loaderEnd(&loader);
    return loaded;
}

int32_t propSetFind(const PropSet* set, const char* name) {
    for (uint32_t index = 0; index < set->count; index++) {
        if (strcmp(set->props[index].name, name) == 0) {
            return (int32_t)index;
        }
    }
    return -1;
}
