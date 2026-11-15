#pragma once

/*
 * The version of the Lua interfaces that mods use: missions, computer
 * opponents and behaviours, and the manifests and data they read. It grows
 * by one whenever a function is added or changes; a mod states the
 * version it needs in mod.lua (`interface = 1`), and the engine refuses a
 * mod that needs a newer one. Scripts read it as mission.interfaceVersion,
 * opponent.interfaceVersion and behaviour.interfaceVersion. The reference
 * of the interfaces, docs/reference/lua.md, is generated from the code.
 *
 * Version 2 added world.attackMove for computer opponents.
 * Version 3 added world.createBuildings and the handler
 * mission.onVideoEnded(name), which tells a mission that its cut-scene has
 * ended.
 */
enum {
    LUA_INTERFACE_VERSION = 3,
};
