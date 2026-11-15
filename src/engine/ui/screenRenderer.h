#pragma once

#include "engine/data/content.h"
#include "engine/data/fontDefinition.h"
#include "engine/platform/platform.h"
#include "engine/render/fonts.h"
#include "engine/ui/panelBuilder.h"

/*
 * Draws screens that are panels alone, such as menus, over a plain
 * background and without a map. It owns the fonts of the game, so the
 * widgets of the screen measure their texts with them. Any game uses it
 * for the screens around its play.
 */
typedef struct ScreenRenderer ScreenRenderer;

/*
 * Creates the renderer with the fonts of the roles, found in the content
 * folders. It returns NULL and says why on the standard error when a font
 * cannot be read or the graphics card refuses a texture.
 */
ScreenRenderer* screenRendererCreate(Platform* platform,
                                     const FontDefinition fonts[FONT_ROLE_COUNT],
                                     const ContentFolders* content);

void screenRendererDestroy(ScreenRenderer* screen);

/* Returns the fonts, which measure the texts of the screen's widgets. */
const Fonts* screenRendererFonts(const ScreenRenderer* screen);

/* Draws the panel's boxes, texts and videos over the background colour, and shows the frame. */
void screenRendererDraw(ScreenRenderer* screen, const PanelList* panel, Color background);
