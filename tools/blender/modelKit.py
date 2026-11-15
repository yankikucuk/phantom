"""Helpers that the model scripts in a game's models folder build with.

A model script describes its model only through these functions, so every
model gets the same kinds of materials and the render tool can rely on
them. Every object hangs below one root at the origin of the model, which
is the point that the sprite's anchor marks, and every object belongs to
one part of the render recipe, such as the hull or the turret of a
vehicle. Parts that turn on their own turn about the vertical axis
through the pivot that the recipe gives them, the origin unless it says
otherwise, and rest on top of the parts below them.

The material that takes the owner's colour is made by houseMaterial. It
writes the value 1 into the render pass named "house", from which the
render tool builds the house-colour mask, and every other material leaves
that pass at 0. Its own colour is a light grey, so the engine can
multiply the shading by any owner's colour.
"""

import math

import bpy

HOUSE_PASS = "house"
ROOT_NAME = "modelRoot"
PART_PROPERTY = "part"

houseGrey = (0.8, 0.8, 0.8)


def resetScene():
    """Empties the scene, so that nothing of Blender's start-up file remains."""
    bpy.ops.wm.read_factory_settings(use_empty=True)


def modelRoot():
    """Returns the root of the model, creating it at the origin when it is missing."""
    root = bpy.data.objects.get(ROOT_NAME)
    if root is None:
        root = bpy.data.objects.new(ROOT_NAME, None)
        bpy.context.scene.collection.objects.link(root)
    return root


def surfaceMaterial(name, color, roughness=0.6, metallic=0.0):
    """Returns a plain material with the given base colour, given as linear red, green and blue."""
    material = bpy.data.materials.new(name)
    shader = material.node_tree.nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (*color, 1.0)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metallic
    return material


def houseMaterial(name="house", roughness=0.5):
    """Returns the material that takes the owner's colour, which writes 1 into the house pass."""
    material = surfaceMaterial(name, houseGrey, roughness)
    output = material.node_tree.nodes.new("ShaderNodeOutputAOV")
    output.aov_name = HOUSE_PASS
    output.inputs["Value"].default_value = 1.0
    return material


def lampMaterial(name, color, strength):
    """Returns a material that glows, which fills the emissive layer.

    Cycles would also sample a glowing mesh as a light, but it orders such
    lights differently from one run to the next, which changes the noise of
    every render. The glow is therefore only seen and reflected, never
    sampled as a light, which keeps the renders identical.
    """
    material = surfaceMaterial(name, color, roughness=0.3)
    material.cycles.emission_sampling = "NONE"
    shader = material.node_tree.nodes["Principled BSDF"]
    shader.inputs["Emission Color"].default_value = (*color, 1.0)
    shader.inputs["Emission Strength"].default_value = strength
    return material


def pivot(name, location, parent=None, part=None):
    """Adds an empty that limbs or other moving pieces hang from, so they turn about it."""
    empty = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(empty)
    empty.parent = parent if parent is not None else modelRoot()
    empty.location = location
    if part is not None:
        empty[PART_PROPERTY] = part
    return empty


def finishObject(item, name, material, location, rotation, parent, part):
    """Names, colours, places and parents a new object, and assigns it to its part."""
    item.name = name
    item.data.name = name
    item.data.materials.append(material)
    item.parent = parent if parent is not None else modelRoot()
    item.location = location
    item.rotation_euler = tuple(math.radians(angle) for angle in rotation)
    if part is not None:
        item[PART_PROPERTY] = part
    return item


def box(name, size, location, material, rotation=(0, 0, 0), parent=None, part=None, bevel=0.0):
    """Adds a box of the given size, centred on its location, with optional rounded edges."""
    bpy.ops.mesh.primitive_cube_add(size=1.0)
    item = bpy.context.object
    item.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    if bevel > 0.0:
        modifier = item.modifiers.new("bevel", "BEVEL")
        modifier.width = bevel
        modifier.segments = 2
    return finishObject(item, name, material, location, rotation, parent, part)


def cylinder(name, radius, depth, location, material, rotation=(0, 0, 0), parent=None, part=None,
             vertices=20):
    """Adds a cylinder along its local vertical axis, centred on its location."""
    bpy.ops.mesh.primitive_cylinder_add(radius=radius, depth=depth, vertices=vertices)
    item = bpy.context.object
    bpy.ops.object.shade_smooth()
    return finishObject(item, name, material, location, rotation, parent, part)


def sphere(name, radius, location, material, parent=None, part=None, scale=(1, 1, 1)):
    """Adds a smooth sphere, which the scale can stretch into an ellipsoid."""
    bpy.ops.mesh.primitive_uv_sphere_add(radius=radius, segments=20, ring_count=10)
    item = bpy.context.object
    item.scale = scale
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    bpy.ops.object.shade_smooth()
    return finishObject(item, name, material, location, (0, 0, 0), parent, part)
