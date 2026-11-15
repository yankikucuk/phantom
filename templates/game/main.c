/*
 * The program of the game. It describes the game to the engine, with its
 * own components and systems, and lets phantomRun do the rest: the
 * window, the lobby, matches, saves, replays and multiplayer. Run it with
 * --headless to play without a window, or --help to see what it takes.
 */
#include "phantom/phantom.h"
#include "simulation/regeneration.h"

int main(int argumentCount, char** arguments) {
    PhantomComponentDefinition components[] = {REGENERATION_COMPONENT};
    PhantomSystemDefinition systems[] = {REGENERATION_SYSTEM};
    PhantomGame game = {
        .interfaceVersion = PHANTOM_VERSION_MAJOR,
        .name = "My Game",
        .version = "0.1.0",
        .dataFolder = "data",
        .defaultMap = "first",
        .components = components,
        .componentCount = 1,
        .systems = systems,
        .systemCount = 1,
    };
    return phantomRun(&game, argumentCount, arguments);
}
