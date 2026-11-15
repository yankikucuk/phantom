# The art track of the tenth milestone

## Context

The sprite pipeline of `thirdMilestoneSecondPart.md` left a list of
things for later. Two of them belong to this track. A turning part had to
turn about the vertical axis through the model's origin, and its shadow
was rendered at its rest angle, so it did not turn, and the hull hid the
turret exactly only while both faced the same way. The owner decided that
turrets turn about their own pivot and that their shadows turn with them.
The art tool `phantomArt` rendered one model at a time, always in both
views, kept no Blender version in its render key and left frames behind
when a recipe shrank; the lead left the choice of improvements to this
track. This note records what was built, where it lives, and the
measurements behind each choice. All figures were taken on the
development Mac (18 cores) with Blender 5.3.0, while the other tracks of
the milestone built and tested in parallel, so the times carry some noise.

## 1. Turrets turn about their pivot, and their shadows turn with them

| Part | Layer | Where |
|---|---|---|
| The pivot of a turning part in the recipe | Toolkit | `strategy/art/recipe.c` |
| Rendering a turning part about its pivot with its own shadow, and the pivot of every facing in the layout | Toolkit (art tool) | `tools/blender/renderSprites.py` |
| Packing the pivots and the turning parts' shadows | Toolkit | `strategy/art/spritePackage.c` |
| The pivots in the frame index, format 2 | Engine | `engine/render/spriteIndex.c` |
| The shadow mask: shadows that overlap darken once | Engine | `engine/platform/graphics.c`, `engine/render/spriteBatch.c` |
| Drawing a turning part and its shadow at the pivot of the hull's facing | Toolkit | `strategy/render/renderer.c` |
| The test tank with its turret 0.12 cells ahead of the middle | Test data | `tests/game/data/models/tank.py`, `tank.lua` |

### How other games do it

Sprite games of the genre draw a turret as a sprite of its own over the
body, at an offset that turns with the body. OpenRA's `Turreted` trait
keeps the offset as a vector in the body's frame (forward, right, up),
rotates it by the body's quantised facing and converts it to the world
before drawing the turret there
(<https://github.com/OpenRA/OpenRA/blob/bleed/OpenRA.Mods.Common/Traits/Turreted.cs>).
The same idea serves here, with one difference: the sprites are rendered
through a camera that foreshortens the ground by the pitch, while the
front view draws the ground without foreshortening
(`spritesAndViews.md`), so the offset must be projected through the
sprite camera, not the ground's. The art tool therefore projects it.

### What was decided

A recipe gives a turning part `pivot = { x = .., y = .. }` in cells, x
forward and y to the left of the model at rest; a part that does not turn
may not have one, and a pivot lies within eight cells of the origin. The
render script renders every frame of a turning part with the pivot moved
onto the render's anchor and turned to the frame's facing, so one set of
frames serves every facing of the hull, exactly as before. For each facing
of the hull it projects the pivot through the view's camera, rounds it to
whole pixels at the largest scale, and writes it into `layout.txt`; the
packer copies those offsets into the index as `pivots = { { x, y }, .. }`
of the part. The renderer draws a turning part, and its shadow, at the
sprite's anchor plus the pivot of the facing that the hull shows, scaled
to the level and put on a whole pixel. The pivot is a point on the ground,
so its height does not enter: the turret keeps its height in its frames,
and on terrain the anchor already stands at the ground's height.

The test tank's turret now sits 0.12 cells ahead of the hull's middle,
which is 15 pixels at the largest scale facing east in the front view.

A turning part faces its own way, so it can no longer be a holdout for, or
be cut by, a part that faces another way. While a turning part renders,
every other part is hidden from the camera and from the shadows, and
while another part renders, the turning part is hidden. The rule that
replaces the holdout is that a turning part rests on top of the parts
below it, as the turret rests on the deck; the test tank's turret ring was
raised by two hundredths of a cell to sit on the deck instead of in it.
Parts that do not turn keep the holdouts and shared shadow of before.

The turning part's shadow comes from the shadow catcher of the same
render as its colour, since the hull is hidden then; it is packed as
shadows of the part's animation, laid out like the first part's. The
hull's shadow comes from the hull's own render for the same reason. A
tank therefore needs two renders per facing and view instead of three.

Turret and hull shadows overlap on the ground beside the hull. Drawn one
after the other, each over the picture, the overlap would be darkened
twice: two shadows of strength 0.8 leave 4 percent of the light instead of
20. The renderer therefore gathers all sprite shadows in a shadow mask: a
target as large as the window into which the shadow quads are drawn with
the blend operation that keeps the larger value, and which one quad then
lays over the picture where the shadows used to be drawn. This also stops
the shadows of neighbouring units from darkening each other, which they
did before. The sprite shader is unchanged: the mask pass draws through
the same shader into an RGBA target, and the overlay samples the mask as
an ordinary premultiplied black image.

### Alternatives and measurements

| Measurement | Before | After |
|---|---|---|
| Tank renders, both views | 192 (64 for shadows) | 128 |
| Tank render time, both views, one Blender | 56.5 s | 45.0 s |
| Frames per view in the atlas | 466 | 498 (32 turret shadows) |
| Front atlas at the largest scale | 2048 × 3648, one page | 2048 × 4080 and 2048 × 160, two pages |
| Committed colour, mask and index, front view | 3.8 MB | 4.4 MB |

- **Shadows per turret facing as frames of their own** (chosen). They add
  one frame per turret facing, 16 percent more atlas area here, and no
  render, because they come from the turret's colour render.
- **A combined shadow for every pair of hull and turret facings.** It
  would need no shadow mask, but 32 × 32 = 1024 shadow frames per view
  instead of 32, many times the whole atlas.
- **Subtracting from the turret's shadow what the hull's covers.** What
  the hull covers depends on the angle between hull and turret, so no
  single frame per turret facing can do it.
- **A turret shadow without a mask.** The double darkening was plain in
  the drawn frames; it is what `shadowMaskTest` shows when the mask is
  switched off (one shadow leaves 127 of 255, two left 63).
- **Computing the pivot's projection in the engine** from the pivot in
  cells. It would duplicate the sprite camera's maths in C and differ from
  the ground's projection in the front view; the tool already projects the
  selection bounds the same way.
- **A holdout plane at the deck's height** instead of the rule that a
  turret rests on the deck. It hides the ground behind it from the camera,
  and with it the shadow catcher, so the turret's shadow would need a
  second render.

### Formats

The frame index moved to format 2 (`SPRITE_INDEX_FORMAT`), which adds the
pivots and the shadows of turning parts. Format 1 still loads: its parts
turn about the origin and only its first part has shadows, as the mod
fixture `desertLook` shows. The job file of the art tool moved to format 2
(`JOB_FORMAT` in `artTool.c`), so every model renders again once.

### Tests

- `spriteIndexTest`: the committed index of both views lists the turret's
  pivots, and each equals the recipe's pivot projected through that view's
  camera; a written index with pivots reads back unchanged; an index of
  format 1 loads, without pivots.
- `renderCacheTest`: the tank's recipe has its pivot; a pivot on a part
  that does not turn, or eight cells away, is refused.
- `spriteTest`: on the graphics card, nearly all owner-coloured pixels of
  each tank's turret show the owner's colour at the pivot of the hull's
  facing, in both views. Drawn at the hull's anchor, the check fails.
- `shadowMaskTest`: two overlapping shadows darken a white ground once,
  shadows stay inside their quads, and a frame without shadows shows none
  of the frame before. With the mask switched off, it fails.

### Limits

- The pivot is rounded to whole pixels at the largest scale, and the
  turret's anchor to a whole pixel of the drawable, so the turret can sit
  half a pixel off at the smaller levels.
- A turning part must rest on top of the parts below it; nothing cuts
  away what of it would hide inside the hull.
- The turret's shadow does not fall on the hull, nor the hull's on the
  turret; the shadows lie on flat ground, as before.
- Projectile sprites draw their parts at the pivots of their heading, but
  their shadow is still only their first part's.

## 2. The art tool

| Part | Layer | Where |
|---|---|---|
| Starting programs and waiting for them, with their output in a log | Engine | `engine/platform/childProcess.c` |
| Texts in the render key | Engine | `engine/art/renderCache.c` |
| Choosing the views to pack | Toolkit | `strategy/art/spritePackage.c` |
| Jobs, views, Blender version, stamps per view | Toolkit (art tool) | `programs/phantomArt/artTool.c` |
| Clearing a view's frames before it renders | Toolkit (art tool) | `tools/blender/renderSprites.py` |

### Several models at once

`--jobs` runs up to that many Blenders at once, one model each. The tool
starts Blender through SDL's process functions with an argument list
rather than through the command processor, so nothing needs quoting, and
polls the running ones every tenth of a second. Every model writes only
its own folder, so the frames do not depend on the job count. When more
than one Blender runs, each gets `--threads` of the cores divided by the
job count, so they do not fight over the cores.

Rendering all six models of the test game in both views, with `--force`:

| Jobs | Wall time | Blender time, summed |
|---|---|---|
| 1 | 121 s | 121 s |
| 2 | 110 s | 213 s |
| 4 | 135 s | 337 s |
| 6 | 170 s | 407 s |

Cycles already spreads one render over every core: a single Blender kept
about ten of the eighteen cores busy, the rest of the time going to
building each model and writing its PNG files. A second Blender fills
those gaps; more only share the same cores and lose time to switching,
the more so since the other tracks kept the machine's load between 30
and 55 during these runs. The tool therefore runs two Blenders by default
on a machine with at least eight cores and one otherwise, and `--jobs`
chooses another count. One Blender rendering several models in turn
would save Blender's start for each model, but it would keep the models'
scenes apart only by care in the script, while separate processes keep
them apart by construction, and it would not fill the idle cores.

The frames of one, two and four jobs were compared file by file: of 2490
PNG files, two or three pixels of the rock differ by at most two steps out
of 255 between any two runs, also between two runs with one job, and all
other files are byte-identical. That small difference is Cycles' own from
one run to the next (a repeat of the old pipeline differed in two pixels
in the same way), not the job count's, and it lies far below what the
packer's averaging and BC7 keep.

### Only the game's view

A game draws only the view of its `game.lua`, so `render` and `pack` work
on that view unless `--both-views` asks for both; the test game keeps both,
because its tests draw both. Each view of a model has its own stamp in
`<frames>/<model>/<view>/stamp.txt`, so rendering the other view later
renders only that one. With two jobs, the six models rendered in 84
seconds for the front view alone against 110 for both, and a run with
nothing changed takes under a second.

### Blender's version in the key

The tool asks Blender for `--version` once and adds its first line, such
as `Blender 5.3.0 (hash 02f0899d78e3 built 2026-11-10 01:31:21)`, and the
view's name to every render key, so a new Blender renders everything
again without `--force`.

### Frames left over

The render script empties a view's folder before it renders it, so the
frames of a recipe with more facings, frames, parts or animations do not
outlive it. A model that the definitions no longer name keeps its folder
in `build/art/frames`, which the packer never reads.

### The sampling grain and a denoiser

The frames show a little grain at 32 samples. Cycles' Open Image Denoise
was tried on the processor, with the albedo and normal passes as guides
and the accurate prefilter, by a copy of the render script with only
those settings changed, rendering all six models in both views:

| Measurement | Without denoiser | With denoiser |
|---|---|---|
| All six models, one job | 121 s | 203 s and 226 s |
| Tank, one job | 45 s | 84 s and 111 s |
| Two runs with one job, files that differ | 2 of 2490, by 2 steps | 1 of 2490, by 1 step |
| One job against four, files that differ | 2 of 2490, by 2 steps | 2 of 2490, by 1 step |
| Changed pixels of the tank against the frames without it | | colour up to 157 steps, shadow alpha up to 186 |

The denoiser keeps the output as repeatable as Cycles itself is, also
across job and thread counts on this machine; its documentation promises
no more than that and warns of small differences between devices
(<https://www.openimagedenoise.org/documentation.html>). It was still
left off. It cost two thirds more render time or worse; it changes the
shadow layer a great deal, because the shadow catcher is denoised too, so
the shadow floor and strength would have to be tuned again; and it
smooths the colour while the owner-colour mask, an AOV, stays as rendered,
so the two would no longer agree to the pixel at the edges. The grain
falls below what the packer's averaging leaves at the scales two and one,
which ordinary displays use. More samples were not measured again: render
time grows with them in proportion, which the third milestone already
weighed.

### Limits

- The render times above share the machine with other work; the job
  count that suits another machine may differ, and `--jobs` sets it.
- A failed render stops the starting of further models, but the running
  ones finish first.

## The committed pages

The normal and emissive pages of the test game are now committed as well:
`.gitignore` kept them out with a comment that the engine did not draw
them, which stopped being true when the ninth milestone (D1) lit the
sprites, and a fresh clone lacked half the pages that
`compressedSpritesPack` expects. With the turret's shadows the atlas of
each view needs a second page, so the test now expects 48 compressed
pages.
