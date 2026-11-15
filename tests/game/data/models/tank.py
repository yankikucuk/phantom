"""The tank of the proving ground: a tracked hull with a turret that turns.

Lengths are in cells, which are the world units of the engine. The model
faces east, along the x axis, and its origin is the middle of the hull on
the ground. The turret sits over the origin, because a part that turns on
its own turns about the vertical axis through the origin.
"""

import modelKit as kit


def buildModel():
    """Builds the hull with its tracks and the separate turret with its gun."""
    steel = kit.surfaceMaterial("steel", (0.16, 0.17, 0.15), roughness=0.45, metallic=0.4)
    rubber = kit.surfaceMaterial("rubber", (0.035, 0.035, 0.035), roughness=0.9)
    wheel = kit.surfaceMaterial("wheel", (0.09, 0.09, 0.085), roughness=0.6, metallic=0.3)
    house = kit.houseMaterial()

    for side, offset in (("left", 0.30), ("right", -0.30)):
        kit.box(side + "Track", (1.0, 0.17, 0.19), (0.0, offset, 0.095), rubber, bevel=0.04,
                part="hull")
        for number, along in enumerate((-0.34, -0.11, 0.11, 0.34)):
            kit.cylinder(side + "Wheel" + str(number), 0.07, 0.03, (along, offset * 1.3, 0.09),
                         wheel, rotation=(90, 0, 0), part="hull")
        kit.box(side + "Fender", (1.02, 0.2, 0.03), (0.0, offset, 0.205), house, part="hull")

    kit.box("hullBody", (0.86, 0.44, 0.16), (0.0, 0.0, 0.25), steel, bevel=0.02, part="hull")
    kit.box("glacis", (0.2, 0.44, 0.1), (0.42, 0.0, 0.27), steel, rotation=(0, 35, 0),
            part="hull")
    kit.box("engineDeck", (0.24, 0.36, 0.03), (-0.3, 0.0, 0.34), house, part="hull")

    kit.box("turretBody", (0.42, 0.34, 0.13), (0.0, 0.0, 0.395), house, bevel=0.03,
            part="turret")
    kit.cylinder("turretRing", 0.15, 0.04, (0.0, 0.0, 0.33), steel, part="turret")
    kit.cylinder("hatch", 0.06, 0.04, (-0.07, 0.07, 0.47), steel, part="turret")
    kit.cylinder("gun", 0.032, 0.5, (0.45, 0.0, 0.40), steel, rotation=(0, 90, 0),
                 part="turret")
    kit.cylinder("muzzle", 0.045, 0.07, (0.69, 0.0, 0.40), steel, rotation=(0, 90, 0),
                 part="turret")
