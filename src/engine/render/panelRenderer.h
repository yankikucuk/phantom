#pragma once

#include "engine/data/content.h"

#include "engine/data/fontDefinition.h"
#include "engine/platform/platform.h"
#include "engine/render/fonts.h"
#include "engine/render/panel.h"
#include "engine/render/spriteBatch.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Draws the items of panels that the engine knows, boxes, texts and
 * videos, into a scene's sprite batch, as an engine service. It owns the
 * game's fonts and their glyph atlas on the graphics card, which it
 * rasterises again only when a new size or another pixel density needs
 * it. A toolkit draws its own kinds of items itself, and may write words
 * of its own through the same fonts.
 */
typedef struct PanelRenderer PanelRenderer;

/*
 * Loads the fonts of the roles, one definition per role in the order of
 * FontRole, from the content folders. A game without fonts gets a renderer
 * that writes nothing. It returns NULL and says why on the standard error
 * when a font cannot be read or the graphics card refuses a texture.
 */
PanelRenderer* panelRendererCreate(Platform* platform, const FontDefinition fonts[FONT_ROLE_COUNT],
                                   const ContentFolders* content);

void panelRendererDestroy(PanelRenderer* panels);

/* Returns the fonts, which measure texts for laying out panels. */
const Fonts* panelRendererFonts(const PanelRenderer* panels);

/* Asks for a size that the scene writes in besides the panel's texts, such as its marks. */
void panelRendererRequest(PanelRenderer* panels, FontRole role, uint32_t size);

/*
 * Makes sure that the glyph atlas holds every size the panel's texts and
 * the requests need, at the pixel density of the display, and uploads it
 * again when it had to be rasterised anew. This happens when a size
 * appears for the first time or the window moves to a display of another
 * density, never on an ordinary frame. The panel may be NULL.
 */
void panelRendererPrepare(PanelRenderer* panels, const RenderPanel* panel, float density);

/* Tells whether texts can be written, which needs fonts and a prepared glyph atlas. */
bool panelRendererCanWrite(const PanelRenderer* panels);

/*
 * Adds a box, a text or a video item to the batch. A text is one quad per
 * visible glyph, its first line's baseline below the top of the item by
 * the ascent. It returns false, and adds nothing, for a kind of a toolkit.
 */
bool panelRendererDrawItem(const PanelRenderer* panels, SpriteBatch* batch, const PanelItem* item);
