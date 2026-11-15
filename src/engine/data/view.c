#include "engine/data/view.h"

#include <string.h>

bool viewParseProjection(const char* name, ViewProjection* projection) {
    if (strcmp(name, "front") == 0) {
        *projection = VIEW_FRONT;
        return true;
    }
    if (strcmp(name, "isometric") == 0) {
        *projection = VIEW_ISOMETRIC;
        return true;
    }
    return false;
}
