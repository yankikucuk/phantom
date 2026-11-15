#pragma once

#include "engine/ui/panelBuilder.h"
#include "strategy/interface/interfaceView.h"

#include <stdint.h>

/*
 * The mission's part of the interface, drawn over the map: the title and
 * the objectives in a box at the top left, each with a mark that is open,
 * done or failed, the messages that are still showing in bands at the
 * bottom, newest last, fading out in their last second, and a banner in
 * the middle once the mission is over, which tells the local player
 * whether it was accomplished or failed. Texts that are too long for
 * their boxes are broken into lines.
 */

/*
 * Adds the mission's items for the local player to the panel, over a map
 * area of the given width at the left of the window. It adds nothing when
 * the view shows no mission.
 */
void missionPanelDescribe(const InterfaceView* view, uint8_t player, float mapWidth,
                          PanelList* panel);
