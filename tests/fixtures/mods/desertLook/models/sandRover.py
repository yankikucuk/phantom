"""The sand rover of the desertLook mod: a light, open buggy on four wheels.

Lengths are in cells, which are the world units of the engine. The model
faces east, along the x axis, and its origin is the middle of the body on
the ground.
"""

import modelKit as kit


def buildModel():
    """Builds the body in the owner's colour, the roll cage, the wheels and a headlight."""
    frame = kit.surfaceMaterial("frame", (0.62, 0.55, 0.42), roughness=0.6)
    steel = kit.surfaceMaterial("steel", (0.16, 0.17, 0.15), roughness=0.45, metallic=0.4)
    rubber = kit.surfaceMaterial("rubber", (0.035, 0.035, 0.035), roughness=0.9)
    house = kit.houseMaterial()
    light = kit.lampMaterial("light", (1.0, 0.9, 0.6), strength=10.0)

    kit.box("body", (0.62, 0.32, 0.1), (0.0, 0.0, 0.17), house, bevel=0.02, part="body")
    kit.box("seat", (0.16, 0.22, 0.08), (-0.08, 0.0, 0.26), frame, part="body")
    for side, offset in (("left", 0.13), ("right", -0.13)):
        kit.cylinder(side + "Bar", 0.015, 0.22, (-0.04, offset, 0.33), steel, part="body")
    kit.box("cage", (0.04, 0.3, 0.02), (-0.04, 0.0, 0.44), steel, part="body")
    for name, along, offset in (("frontLeft", 0.22, 0.2), ("frontRight", 0.22, -0.2),
                                ("rearLeft", -0.22, 0.2), ("rearRight", -0.22, -0.2)):
        kit.cylinder(name, 0.09, 0.07, (along, offset, 0.09), rubber, rotation=(90, 0, 0),
                     part="body")
    kit.sphere("headlight", 0.03, (0.32, 0.0, 0.2), light, part="body")
