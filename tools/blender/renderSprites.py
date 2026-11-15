"""Renders the sprite frames of one model in Blender without a window.

The program phantomArt writes a job file and runs this script as

    blender --background --factory-startup --python renderSprites.py -- job.json

The job names the model script, the folder for the frames, the game's view
settings, the camera views to render and the render recipe: the facings,
the parts with their pivots and their animations. The script builds the
model, then renders every part, facing and animation frame in each view
with one orthographic camera at the game's pitch and one fixed sun, as
docs/decisions/spritesAndViews.md describes. A view's folder is emptied
before it is rendered, so no frame of a larger earlier recipe remains.

Cycles renders on the processor with a fixed seed and a fixed number of
samples, so the same job gives the same pixels. Every render writes one
multilayer OpenEXR file, and the script turns its passes into the layers
of the frame, each an 8-bit PNG file:

- Color: the shaded model with soft edges, premultiplied by its alpha.
- Mask: 1 where the material takes the owner's colour, from the "house" pass.
- Shadow: black with the shadow's strength as alpha, from a shadow catcher
  on the ground. The first part has it, and the parts that do not turn
  cast their shadows into it. Every turning part has a shadow of its own,
  which turns with it, as docs/decisions/tenthMilestoneArt.md describes.
- Normal: the surface direction seen from the camera, x to the right, y up
  and z toward the camera, each mapped from -1..1 to 0..255.
- Emissive: the light that glowing materials give off, premultiplied, with
  an alpha of zero, because the light adds to whatever lies below it.

The model's origin is the anchor of the sprite. It falls on the corner
between the four middle pixels of every render, and both sides of every
render are multiples of twice the job's alignment, so the anchor lies a
whole number of alignment steps from every edge, as the packer needs.

A turning part, such as a turret, turns about the vertical axis through
its pivot, a point of the model on the ground given in cells. Its frames
are rendered with the pivot on the anchor and the other parts hidden, so
one frame serves every facing of the hull, and the layout lists where the
pivot appears in every facing of the hull, which the engine adds to the
sprite's anchor when it draws the part.
"""

import importlib.util
import json
import math
import os
import shutil
import sys
import time

import bpy
import numpy
import OpenImageIO as oiio
from mathutils import Vector

# Importing the model scripts must not leave compiled files in the game's folders.
sys.dont_write_bytecode = True
toolFolder = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, toolFolder)

import modelKit as kit  # noqa: E402 (the tool's folder must be on the path first)

SAMPLES = 32
SEED = 7
# Every render keeps this many pixels around the model and its shadow.
MARGIN = 12
SUN_ELEVATION = math.radians(55.0)
SUN_STRENGTH = 1.7
SKY_COLOR = (0.62, 0.68, 0.78)
SKY_STRENGTH = 0.45
# The shadow layer keeps this share of the darkening that the shadow catcher measures.
SHADOW_STRENGTH = 0.8
# Darkening below this share comes from the sky, not the sun, and is left out of the shadow.
SHADOW_FLOOR = 0.06
# The sun comes from the left of the screen and a little from the viewer's side.
SUN_FROM_RIGHT = -1.0
SUN_FROM_FRONT = -0.35
# The camera turns by this many degrees about the vertical axis in each view.
VIEW_TURNS = {"front": 0.0, "isometric": -45.0}
LAYERS = ("Color", "Mask", "Normal", "Emissive")


def readJob():
    """Reads the job file that follows the "--" on Blender's command line."""
    arguments = sys.argv[sys.argv.index("--") + 1:]
    with open(arguments[0], encoding="utf-8") as jobFile:
        return json.load(jobFile)


def loadModelScript(path):
    """Imports the model script, which defines buildModel and may define poseModel."""
    name = os.path.splitext(os.path.basename(path))[0]
    specification = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(specification)
    specification.loader.exec_module(module)
    return module


def configureRender(scene):
    """Sets up Cycles on the processor with fixed sampling and the render passes."""
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = SAMPLES
    scene.cycles.seed = SEED
    scene.cycles.use_animated_seed = False
    scene.cycles.use_adaptive_sampling = False
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 4
    scene.render.film_transparent = True
    scene.render.resolution_percentage = 100
    scene.render.use_persistent_data = True
    settings = scene.render.image_settings
    settings.media_type = "MULTI_LAYER_IMAGE"
    settings.file_format = "OPEN_EXR_MULTILAYER"
    settings.color_depth = "32"
    layer = scene.view_layers[0]
    layer.use_pass_normal = True
    layer.use_pass_emit = True
    layer.cycles.use_pass_shadow_catcher = True
    house = layer.aovs.add()
    house.name = kit.HOUSE_PASS
    house.type = "VALUE"


def addSky(scene):
    """Adds a soft sky light, which brightens the faces that the sun misses."""
    world = bpy.data.worlds.new("sky")
    background = world.node_tree.nodes["Background"]
    background.inputs["Color"].default_value = (*SKY_COLOR, 1.0)
    background.inputs["Strength"].default_value = SKY_STRENGTH
    scene.world = world


def addGround(scene):
    """Adds a large ground plane that only catches shadows."""
    mesh = bpy.data.meshes.new("ground")
    size = 50.0
    mesh.from_pydata([(-size, -size, 0), (size, -size, 0), (size, size, 0), (-size, size, 0)],
                     [], [(0, 1, 2, 3)])
    ground = bpy.data.objects.new("ground", mesh)
    ground.is_shadow_catcher = True
    scene.collection.objects.link(ground)


def addSun(scene):
    """Adds the sun, which the views turn with the camera."""
    light = bpy.data.lights.new("sun", "SUN")
    light.energy = SUN_STRENGTH
    light.angle = math.radians(4.0)
    sun = bpy.data.objects.new("sun", light)
    scene.collection.objects.link(sun)
    return sun


def addCamera(scene):
    """Adds the orthographic camera."""
    data = bpy.data.cameras.new("camera")
    data.type = "ORTHO"
    data.sensor_fit = "HORIZONTAL"
    data.clip_start = 0.1
    data.clip_end = 100.0
    camera = bpy.data.objects.new("camera", data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    return camera


def aimView(camera, sun, pitch, turn):
    """Points the camera at the origin at the game's pitch and turns the sun with it."""
    camera.rotation_euler = (math.radians(90.0 - pitch), 0.0, math.radians(turn))
    rotation = camera.rotation_euler.to_matrix()
    forward = rotation @ Vector((0.0, 0.0, -1.0))
    camera.location = -forward * 20.0
    right = rotation @ Vector((1.0, 0.0, 0.0))
    ahead = Vector((forward.x, forward.y, 0.0)).normalized()
    across = (right * -SUN_FROM_RIGHT + ahead * -SUN_FROM_FRONT).normalized()
    travel = across * math.cos(SUN_ELEVATION) - Vector((0.0, 0.0, 1.0)) * math.sin(SUN_ELEVATION)
    sun.rotation_euler = (-travel).to_track_quat("Z", "Y").to_euler()
    return rotation


def pivotOf(part):
    """Returns the pivot of a part in cells, which is the origin for a part that does not turn."""
    if not part.get("turns", False):
        return Vector((0.0, 0.0, 0.0))
    x, y = part.get("pivot", (0.0, 0.0))
    return Vector((x, y, 0.0))


def partsOf(recipe):
    """Lists the mesh objects of every part. Objects without a part belong to the first one."""
    names = [part["name"] for part in recipe["parts"]]
    parts = {name: [] for name in names}
    for item in bpy.data.objects:
        if item.type != "MESH" or item.name == "ground":
            continue
        part = item.get(kit.PART_PROPERTY, names[0])
        if part not in parts:
            raise SystemExit("renderSprites: the object %s names the unknown part %s"
                             % (item.name, part))
        parts[part].append(item)
    return parts


def modelPoints(parts):
    """Returns the corners of every object's bounds in model coordinates."""
    points = []
    for objects in parts.values():
        for item in objects:
            matrix = item.matrix_world
            points.extend(matrix @ Vector(corner) for corner in item.bound_box)
    return points


def everyPose(model, recipe):
    """Yields once for every animation frame of the recipe after posing the model."""
    for part in recipe["parts"]:
        for animation in part["animations"]:
            for frame in range(animation["frames"]):
                if hasattr(model, "poseModel"):
                    model.poseModel(animation["name"], frame / animation["frames"])
                bpy.context.view_layer.update()
                yield


def measureModel(model, recipe, parts):
    """Returns the largest distance of a part from its vertical axis and the greatest height.

    A part that does not turn turns with the model about the origin, and a
    turning part is rendered about its own pivot, so each is measured from
    the axis it turns about.
    """
    reach = 0.0
    top = 0.0
    for pose in everyPose(model, recipe):
        for part in recipe["parts"]:
            centre = pivotOf(part)
            for point in modelPoints({part["name"]: parts[part["name"]]}):
                reach = max(reach, math.hypot(point.x - centre.x, point.y - centre.y))
                top = max(top, point.z)
    return reach, top


def roundUp(value, step):
    return int(math.ceil(value / step)) * step


def renderSize(reach, top, pitch, pixelsPerUnit, alignment):
    """Chooses a render size that holds the model in every facing together with its shadow."""
    shadowReach = top / math.tan(SUN_ELEVATION)
    across = (reach + shadowReach) * pixelsPerUnit + MARGIN
    up = (reach * math.sin(math.radians(pitch)) + top * math.cos(math.radians(pitch))) \
        * pixelsPerUnit + MARGIN
    down = (reach + shadowReach) * math.sin(math.radians(pitch)) * pixelsPerUnit + MARGIN
    halfWidth = roundUp(across, alignment)
    halfHeight = roundUp(max(up, down), alignment)
    return 2 * halfWidth, 2 * halfHeight


def selectionBounds(root, parts, rotation, pixelsPerUnit):
    """Projects the model's bounding box onto the screen, in pixels from the anchor."""
    bpy.context.view_layer.update()
    right = rotation @ Vector((1.0, 0.0, 0.0))
    up = rotation @ Vector((0.0, 1.0, 0.0))
    inverse = root.matrix_world.inverted()
    local = [inverse @ point for point in modelPoints(parts)]
    low = Vector((min(p.x for p in local), min(p.y for p in local), min(p.z for p in local)))
    high = Vector((max(p.x for p in local), max(p.y for p in local), max(p.z for p in local)))
    corners = [root.matrix_world @ Vector((x, y, z)) for x in (low.x, high.x)
               for y in (low.y, high.y) for z in (low.z, high.z)]
    across = [corner.dot(right) * pixelsPerUnit for corner in corners]
    down = [-corner.dot(up) * pixelsPerUnit for corner in corners]
    return (math.floor(min(across)), math.floor(min(down)), math.ceil(max(across)),
            math.ceil(max(down)))


def showPart(recipe, parts, shown, othersCastShadows):
    """Shows one part to the camera. Earlier parts hide what lies behind them; later ones vanish.

    A later part is drawn over the shown one in the game, so it is hidden
    from the camera, and it casts shadows only when they are asked for. An
    earlier part is drawn below the shown one, so it becomes a holdout that
    cuts away whatever of the shown part it covers.

    A turning part faces its own way, so it can neither be a holdout nor
    cast its shadow into another part's frame: it is hidden whenever
    another part is shown, and every other part is hidden while it is
    shown. It sits on top of the parts below it, so nothing of them covers
    it in the game either.
    """
    turning = {part["name"] for part in recipe["parts"] if part.get("turns", False)}
    names = list(parts)
    for index, name in enumerate(names):
        isShown = name == shown
        alone = shown in turning or name in turning
        earlier = index < names.index(shown) and not alone
        castsShadow = isShown or earlier or (othersCastShadows and not alone)
        for item in parts[name]:
            item.visible_camera = isShown or earlier
            item.visible_shadow = castsShadow
            item.is_holdout = earlier


def readPasses(path):
    """Reads every pass of a multilayer OpenEXR file as an array of floats per pass name."""
    image = oiio.ImageInput.open(path)
    passes = {}
    subimage = 0
    while image.seek_subimage(subimage, 0):
        spec = image.spec()
        pixels = image.read_image(subimage, 0, 0, spec.nchannels, oiio.FLOAT)
        name = spec.channelnames[0].split(".")[1]
        passes[name] = numpy.asarray(pixels).reshape(spec.height, spec.width, spec.nchannels)
        subimage += 1
    image.close()
    return passes


def encodeSrgb(linear):
    """Applies the sRGB transfer curve to linear values between 0 and 1."""
    linear = numpy.clip(linear, 0.0, 1.0)
    return numpy.where(linear <= 0.0031308, linear * 12.92,
                       1.055 * numpy.power(linear, 1.0 / 2.4) - 0.055)


def unpremultiply(values, alpha):
    """Divides premultiplied values by the alpha, leaving uncovered pixels at zero."""
    safe = numpy.where(alpha > 1.0e-6, alpha, 1.0)
    return numpy.where(alpha > 1.0e-6, values / safe, 0.0)


def toBytes(values):
    return numpy.round(numpy.clip(values, 0.0, 1.0) * 255.0).astype(numpy.uint8)


def writePng(path, rgba):
    """Writes an image of floats between 0 and 1 as an 8-bit RGBA PNG file."""
    height, width = rgba.shape[:2]
    buffer = oiio.ImageBuf(oiio.ImageSpec(width, height, 4, oiio.UINT8))
    buffer.set_pixels(oiio.ROI(), numpy.ascontiguousarray(toBytes(rgba)))
    if not buffer.write(path):
        raise SystemExit("renderSprites: %s cannot be written: %s" % (path, buffer.geterror()))


def makeLayers(passes, rotation):
    """Turns the passes of one render into the colour, mask, normal and emissive layers."""
    combined = passes["Combined"]
    alpha = numpy.clip(combined[:, :, 3:4], 0.0, 1.0)
    opaque = numpy.ones_like(alpha)
    color = encodeSrgb(unpremultiply(combined[:, :, :3], alpha)) * alpha
    mask = numpy.clip(unpremultiply(passes[kit.HOUSE_PASS][:, :, :1], alpha), 0.0, 1.0)
    emission = encodeSrgb(unpremultiply(passes["Emission"], alpha)) * alpha
    normal = unpremultiply(passes["Normal"], alpha)
    # The normal pass is in world space; the inverse of the camera's rotation turns it to view space.
    toCamera = numpy.array(rotation.transposed(), dtype=numpy.float32)
    normal = normal @ toCamera.T
    length = numpy.linalg.norm(normal, axis=2, keepdims=True)
    normal = numpy.where(length > 1.0e-6, normal / numpy.maximum(length, 1.0e-6), 0.0)
    return {
        "Color": numpy.concatenate([color, alpha], axis=2),
        "Mask": numpy.concatenate([mask, mask, mask, opaque], axis=2),
        "Normal": numpy.concatenate([(normal * 0.5 + 0.5) * (alpha > 0), alpha], axis=2),
        "Emissive": numpy.concatenate([emission, numpy.zeros_like(alpha)], axis=2),
    }


def shadowLayer(passes):
    """Turns the shadow catcher pass into black with the shadow's strength as its alpha.

    The model also hides a little of the sky from the ground far around it.
    That faint darkening would make every shadow frame as large as the
    render, so the darkening below the floor is dropped and the rest is
    stretched back to the full range.
    """
    darkening = numpy.clip(1.0 - passes["Shadow Catcher"][:, :, :1], 0.0, 1.0)
    shadow = numpy.clip((darkening - SHADOW_FLOOR) / (1.0 - SHADOW_FLOOR), 0.0, 1.0)
    shadow *= SHADOW_STRENGTH
    return numpy.concatenate([numpy.zeros_like(shadow).repeat(3, axis=2), shadow], axis=2)


def render(scene, scratchPath):
    """Renders the scene into the scratch file and returns its passes."""
    scene.render.filepath = scratchPath
    bpy.ops.render.render(write_still=True)
    return readPasses(scratchPath)


def castsIntoFirst(recipe):
    """Tells whether a later part that does not turn casts its shadow into the first part's."""
    return any(not part.get("turns", False) for part in recipe["parts"][1:])


def renderFrame(scene, scratchPath, rotation, recipe, parts, partNumber):
    """Renders the layers of one frame of a part. It returns them and the number of renders.

    The first part gets the shadow of itself and of the later parts that
    do not turn, and a turning part gets its own. When a later part that
    does not turn casts a shadow into the first part's, that shadow must not
    fall onto the first part itself, so it comes from a second render.
    """
    part = recipe["parts"][partNumber]
    turns = part.get("turns", False)
    showPart(recipe, parts, part["name"], False)
    passes = render(scene, scratchPath)
    layers = makeLayers(passes, rotation)
    if partNumber > 0 and not turns:
        return layers, 1
    if turns or not castsIntoFirst(recipe):
        layers["Shadow"] = shadowLayer(passes)
        return layers, 1
    showPart(recipe, parts, part["name"], True)
    layers["Shadow"] = shadowLayer(render(scene, scratchPath))
    return layers, 2


def turnedOnGround(point, turn):
    """Turns a point about the vertical axis through the origin by the angle in radians."""
    return Vector((point.x * math.cos(turn) - point.y * math.sin(turn),
                   point.x * math.sin(turn) + point.y * math.cos(turn), 0.0))


def pivotOffsets(recipe, rotation, pixelsPerUnit):
    """Projects the pivot of every turning part in every facing, in whole pixels from the anchor.

    The pivot lies on the ground, so its height does not enter, and it is
    projected through the same camera as the frames, which foreshortens the
    ground by the pitch in both views.
    """
    right = rotation @ Vector((1.0, 0.0, 0.0))
    up = rotation @ Vector((0.0, 1.0, 0.0))
    facings = recipe["facings"]
    offsets = []
    for partNumber, part in enumerate(recipe["parts"]):
        pivot = pivotOf(part)
        if pivot.length == 0.0:
            continue
        for facing in range(facings):
            point = turnedOnGround(pivot, 2.0 * math.pi * facing / facings)
            across = round(point.dot(right) * pixelsPerUnit)
            down = round(-point.dot(up) * pixelsPerUnit)
            offsets.append((partNumber, facing, across, down))
    return offsets


def writeLayout(folder, width, height, bounds, offsets):
    """Writes the render size, the anchor, the selection bounds and the pivots of every facing."""
    with open(os.path.join(folder, "layout.txt"), "w", encoding="utf-8") as layout:
        layout.write("size %d %d\n" % (width, height))
        layout.write("anchor %d %d\n" % (width // 2, height // 2))
        for facing, box in enumerate(bounds):
            layout.write("bounds %d %d %d %d %d\n" % (facing, *box))
        for offset in offsets:
            layout.write("pivot %d %d %d %d\n" % offset)


def placeModel(root, part, facing, facings):
    """Turns the model to the facing about the part's pivot, which comes to lie on the origin."""
    turn = 2.0 * math.pi * facing / facings
    root.rotation_euler.z = turn
    root.location = -turnedOnGround(pivotOf(part), turn)


def renderView(job, model, parts, root, camera, sun, view, size):
    """Renders every part, animation, facing and frame of one view. It returns the render count."""
    scene = bpy.context.scene
    pixelsPerUnit = job["pixelsPerCell"] * job["scale"]
    rotation = aimView(camera, sun, job["pitch"], VIEW_TURNS[view])
    camera.data.ortho_scale = size[0] / pixelsPerUnit
    scene.render.resolution_x, scene.render.resolution_y = size
    folder = os.path.join(job["output"], view)
    # The frames of an earlier, larger recipe must not outlive it.
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    scratch = os.path.join(job["output"], "render.exr")
    facings = job["facings"]
    bounds = []
    root.location = (0.0, 0.0, 0.0)
    for facing in range(facings):
        root.rotation_euler.z = 2.0 * math.pi * facing / facings
        bounds.append(selectionBounds(root, parts, rotation, pixelsPerUnit))
    writeLayout(folder, size[0], size[1], bounds, pivotOffsets(job, rotation, pixelsPerUnit))
    renders = 0
    for partNumber, part in enumerate(job["parts"]):
        for animation in part["animations"]:
            target = os.path.join(folder, part["name"], animation["name"])
            os.makedirs(target, exist_ok=True)
            for frame in range(animation["frames"]):
                if hasattr(model, "poseModel"):
                    model.poseModel(animation["name"], frame / animation["frames"])
                for facing in range(facings):
                    placeModel(root, part, facing, facings)
                    layers, count = renderFrame(scene, scratch, rotation, job, parts, partNumber)
                    stem = os.path.join(target, "facing%dFrame%d" % (facing, frame))
                    for name, pixels in layers.items():
                        writePng(stem + name + ".png", pixels)
                    renders += count
    os.remove(scratch)
    return renders


def main():
    started = time.perf_counter()
    job = readJob()
    kit.resetScene()
    model = loadModelScript(job["model"])
    model.buildModel()
    scene = bpy.context.scene
    configureRender(scene)
    addSky(scene)
    addGround(scene)
    sun = addSun(scene)
    camera = addCamera(scene)
    root = kit.modelRoot()
    parts = partsOf(job)
    reach, top = measureModel(model, job, parts)
    pixelsPerUnit = job["pixelsPerCell"] * job["scale"]
    renders = 0
    size = renderSize(reach, top, job["pitch"], pixelsPerUnit, job["alignment"])
    for view in job["views"]:
        renders += renderView(job, model, parts, root, camera, sun, view, size)
    # The saved model shows every part at rest, as its script built it.
    root.rotation_euler.z = 0.0
    root.location = (0.0, 0.0, 0.0)
    for objects in parts.values():
        for item in objects:
            item.visible_camera = item.visible_shadow = True
            item.is_holdout = False
    bpy.ops.wm.save_as_mainfile(filepath=job["blend"], compress=True)
    seconds = time.perf_counter() - started
    print("renderSprites: %d renders in %.1f seconds" % (renders, seconds))


main()
