/*
 * The program of the proving ground, the engine's test game, until the
 * game moves into a project of its own. Like any game made with the
 * engine, it only describes itself through the public interface and lets
 * phantomRun do the rest.
 */
#include "phantom/game.h"

int main(int argumentCount, char** arguments) {
    PhantomGame game = {
        .interfaceVersion = PHANTOM_VERSION_MAJOR,
        .name = "Proving Ground",
        .version = "0.1.0",
        .dataFolder = "games/proving",
        .defaultMap = "crossing",
        /* Its mission and opponent are still Lua scripts, until it is rewritten in C. */
        .modding = PHANTOM_MOD_MISSIONS | PHANTOM_MOD_OPPONENTS,
    };
    return phantomRun(&game, argumentCount, arguments);
}
