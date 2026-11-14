"""Renders the frames of the test video of the proving ground in Blender.

The proving ground needs a cinematic video that raises no licence
questions, as the owner decided for its test art, so this script films
the game's own test models: a blue outpost with its tanks and riflemen
holds the middle of a sandy plain while two red tanks drive in, and the
camera circles the scene once. tools/video/makeTestVideo.sh runs it as

    blender --background --factory-startup --python renderTestVideo.py -- frames 1920 1080

and encodes the frames with the test music into the game's WebM files.
EEVEE renders the frames, because the video only needs to look like a
video; the sprites keep using Cycles for their fixed, exact pixels.
"""

import importlib.util
import math
import os
import sys

import bpy

sys.dont_write_bytecode = True
toolFolder = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(toolFolder, "..", "blender"))

import modelKit as kit  # noqa: E402 (the model kit's folder must be on the path first)

MODEL_FOLDER = os.path.join(toolFolder, "..", "..", "games", "proving", "models")
FRAMES_PER_SECOND = 30
SECONDS = 18
BLUE = (0.05, 0.16, 0.6)
RED = (0.6, 0.06, 0.04)


def loadModel(name):
    """Builds a model from its script and returns its root, renamed so the next model gets its own."""
    path = os.path.join(MODEL_FOLDER, name + ".py")
    specification = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(specification)
    specification.loader.exec_module(module)
    module.buildModel()
    root = bpy.data.objects[kit.ROOT_NAME]
    root.name = name + "Source"
    return root


def teamMaterial(name, color):
    """A copy of the owner's material in the team's colour."""
    material = kit.surfaceMaterial(name, color, roughness=0.5)
    return material


def place(source, location, facing, color, team):
    """Copies a model with all its parts to a place and paints its owner's parts in the team colour."""
    material = bpy.data.materials.get(team) or teamMaterial(team, color)

    def copyTree(original, parent):
        duplicate = original.copy()
        bpy.context.scene.collection.objects.link(duplicate)
        duplicate.parent = parent
        for slot in duplicate.material_slots:
            if slot.material is not None and slot.material.name.startswith("house"):
                slot.link = "OBJECT"
                slot.material = material
        for child in original.children:
            copyTree(child, duplicate)
        return duplicate

    copy = copyTree(source, None)
    copy.location = location
    copy.rotation_euler = (0.0, 0.0, math.radians(facing))
    return copy


def hide(source):
    """Keeps the original models out of the picture; only their copies are filmed."""
    for item in [source, *source.children_recursive]:
        item.hide_render = True


def addGround(scene):
    """A wide plain of sand whose colour varies softly."""
    mesh = bpy.data.meshes.new("plain")
    size = 60.0
    mesh.from_pydata([(-size, -size, 0), (size, -size, 0), (size, size, 0), (-size, size, 0)],
                     [], [(0, 1, 2, 3)])
    plain = bpy.data.objects.new("plain", mesh)
    material = bpy.data.materials.new("sand")
    nodes = material.node_tree.nodes
    shader = nodes["Principled BSDF"]
    shader.inputs["Roughness"].default_value = 0.95
    noise = nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 0.35
    ramp = nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].color = (0.42, 0.33, 0.2, 1.0)
    ramp.color_ramp.elements[1].color = (0.62, 0.5, 0.32, 1.0)
    material.node_tree.links.new(noise.outputs["Fac"], ramp.inputs["Fac"])
    material.node_tree.links.new(ramp.outputs["Color"], shader.inputs["Base Color"])
    plain.data.materials.append(material)
    scene.collection.objects.link(plain)


def addLight(scene):
    """A low sun from the south-west and a pale sky."""
    light = bpy.data.lights.new("sun", "SUN")
    light.energy = 3.2
    sun = bpy.data.objects.new("sun", light)
    sun.rotation_euler = (math.radians(50.0), 0.0, math.radians(-40.0))
    scene.collection.objects.link(sun)
    world = bpy.data.worlds.new("sky")
    background = world.node_tree.nodes["Background"]
    background.inputs["Color"].default_value = (0.55, 0.62, 0.75, 1.0)
    background.inputs["Strength"].default_value = 0.8
    scene.world = world


def addCamera(scene):
    """A camera that circles the outpost once, looking at it from above."""
    data = bpy.data.cameras.new("camera")
    data.lens = 32.0
    camera = bpy.data.objects.new("camera", data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    target = bpy.data.objects.new("target", None)
    target.location = (0.0, 0.0, 0.4)
    scene.collection.objects.link(target)
    aim = camera.constraints.new("TRACK_TO")
    aim.target = target
    aim.track_axis = "TRACK_NEGATIVE_Z"
    aim.up_axis = "UP_Y"
    last = FRAMES_PER_SECOND * SECONDS
    for frame in range(1, last + 1, 10):
        turn = 2.0 * math.pi * (frame - 1) / last
        camera.location = (9.0 * math.cos(turn), 9.0 * math.sin(turn), 3.6)
        camera.keyframe_insert("location", frame=frame)


def stage(scene):
    """Places the blue base and the red tanks, which drive in during the video."""
    outpost = loadModel("outpost")
    tank = loadModel("tank")
    rifleman = loadModel("rifleman")
    place(outpost, (0.0, 0.0, 0.0), 0, BLUE, "houseBlue")
    place(tank, (-1.8, 1.4, 0.0), 30, BLUE, "houseBlue")
    place(tank, (-1.6, -1.6, 0.0), -25, BLUE, "houseBlue")
    for number in range(4):
        place(rifleman, (1.6 + 0.4 * (number % 2), -0.8 + 0.5 * number, 0.0), 10, BLUE, "houseBlue")
    last = FRAMES_PER_SECOND * SECONDS
    for number, side in enumerate((1.2, -1.0)):
        raider = place(tank, (9.0, side * 2.5, 0.0), 180, RED, "houseRed")
        raider.keyframe_insert("location", frame=1)
        raider.location = (3.4 + number * 0.6, side * 1.8, 0.0)
        raider.keyframe_insert("location", frame=last)
    for source in (outpost, tank, rifleman):
        hide(source)


def configure(scene, folder, width, height):
    """Renders every frame with EEVEE into numbered PNG files."""
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = width
    scene.render.resolution_y = height
    scene.render.resolution_percentage = 100
    scene.render.fps = FRAMES_PER_SECOND
    scene.frame_start = 1
    scene.frame_end = FRAMES_PER_SECOND * SECONDS
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGB"
    scene.render.filepath = os.path.join(folder, "frame")


def main():
    arguments = sys.argv[sys.argv.index("--") + 1:]
    folder, width, height = arguments[0], int(arguments[1]), int(arguments[2])
    kit.resetScene()
    scene = bpy.context.scene
    addGround(scene)
    addLight(scene)
    addCamera(scene)
    stage(scene)
    configure(scene, folder, width, height)
    bpy.ops.render.render(animation=True)


main()
