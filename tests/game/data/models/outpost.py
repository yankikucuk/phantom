"""The outpost of the proving ground: a small fortified building of two by two cells.

Lengths are in cells, which are the world units of the engine. The origin
is the middle of the footprint on the ground, so the building covers the
square from -1 to 1 along both axes. A lamp on the mast fills the
emissive layer.
"""

import modelKit as kit


def buildModel():
    """Builds the base, the block with its roof in the owner's colour, a gun, a mast and a lamp."""
    concrete = kit.surfaceMaterial("concrete", (0.42, 0.41, 0.38), roughness=0.85)
    steel = kit.surfaceMaterial("steel", (0.15, 0.16, 0.15), roughness=0.45, metallic=0.4)
    window = kit.surfaceMaterial("window", (0.02, 0.03, 0.04), roughness=0.2)
    house = kit.houseMaterial()
    lamp = kit.lampMaterial("lamp", (1.0, 0.55, 0.12), strength=12.0)

    kit.box("base", (1.9, 1.9, 0.12), (0.0, 0.0, 0.06), concrete, bevel=0.04)
    kit.box("block", (1.3, 1.2, 0.46), (0.0, 0.05, 0.35), concrete, bevel=0.03)
    kit.box("roof", (1.36, 1.26, 0.06), (0.0, 0.05, 0.61), house, bevel=0.02)
    kit.box("door", (0.04, 0.34, 0.26), (0.66, -0.25, 0.25), steel)
    for number, along in enumerate((-0.35, 0.0, 0.35)):
        kit.box("slit" + str(number), (0.05, 0.22, 0.05), (0.66, along + 0.15, 0.48), window)
        kit.box("rearSlit" + str(number), (0.22, 0.05, 0.05), (along, -0.56, 0.48), window)

    kit.cylinder("gunMount", 0.18, 0.12, (0.15, 0.15, 0.7), steel)
    kit.cylinder("gun", 0.035, 0.55, (0.45, 0.15, 0.73), steel, rotation=(0, 90, 0))
    kit.cylinder("mast", 0.025, 0.6, (-0.45, -0.35, 0.94), steel)
    kit.sphere("lamp", 0.05, (-0.45, -0.35, 1.26), lamp)
    kit.box("flag", (0.02, 0.26, 0.15), (-0.45, -0.22, 1.12), house)
