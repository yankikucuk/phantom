#include "phantom/version.h"

PhantomVersion phantomVersion(void) {
    PhantomVersion version = {PHANTOM_VERSION_MAJOR, PHANTOM_VERSION_MINOR, PHANTOM_VERSION_PATCH};
    return version;
}

const char* phantomVersionText(void) {
    return PHANTOM_VERSION_TEXT;
}
