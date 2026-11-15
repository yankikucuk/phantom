"""A rock formation of the proving ground: a few weathered boulders on the ground.

Lengths are in cells, which are the world units of the engine. The origin
is the middle of the formation on the ground, and the boulders fill about
a circle of one cell's radius around it. A prop has no owner, so no part
uses the house colour.
"""

import modelKit as kit


def buildModel():
    """Builds three boulders of different sizes and a few stones at their feet."""
    stone = kit.surfaceMaterial("stone", (0.36, 0.34, 0.31), roughness=0.95)
    darkStone = kit.surfaceMaterial("darkStone", (0.22, 0.21, 0.2), roughness=0.95)
    lichen = kit.surfaceMaterial("lichen", (0.33, 0.36, 0.22), roughness=1.0)

    kit.sphere("mainBoulder", 0.55, (0.05, 0.0, 0.32), stone, scale=(1.0, 0.85, 0.75))
    kit.sphere("sideBoulder", 0.36, (-0.5, 0.32, 0.2), darkStone, scale=(1.1, 0.9, 0.7))
    kit.sphere("lowBoulder", 0.3, (0.48, -0.42, 0.14), stone, scale=(1.2, 1.0, 0.55))
    kit.sphere("moss", 0.3, (0.0, 0.05, 0.7), lichen, scale=(0.9, 0.8, 0.25))
    for number, (x, y) in enumerate(((-0.75, -0.2), (0.7, 0.35), (-0.15, -0.72), (0.2, 0.75))):
        kit.sphere("pebble" + str(number), 0.09, (x, y, 0.05), darkStone, scale=(1.3, 1.0, 0.7))
