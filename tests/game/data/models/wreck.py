"""The burnt-out wreck of a light vehicle, a prop of the proving ground.

Lengths are in cells, which are the world units of the engine. The wreck
faces east, along the x axis, and its origin is the middle of its hull on
the ground. It lies tilted, with a wheel lost and its plates scorched.
"""

import modelKit as kit


def buildModel():
    """Builds the tilted hull, the remaining wheels, a bent gun and loose plates."""
    burnt = kit.surfaceMaterial("burnt", (0.09, 0.08, 0.075), roughness=0.9, metallic=0.2)
    rust = kit.surfaceMaterial("rust", (0.3, 0.15, 0.07), roughness=0.85, metallic=0.3)
    rubber = kit.surfaceMaterial("rubber", (0.03, 0.03, 0.03), roughness=0.95)

    kit.box("hull", (0.78, 0.4, 0.18), (0.0, 0.0, 0.17), rust, rotation=(6, -4, 8), bevel=0.02)
    kit.box("cabin", (0.3, 0.34, 0.14), (-0.12, 0.0, 0.32), burnt, rotation=(6, -4, 8),
            bevel=0.02)
    for number, (x, y) in enumerate(((0.26, 0.24), (-0.26, 0.24), (0.26, -0.24))):
        kit.cylinder("wheel" + str(number), 0.09, 0.06, (x, y, 0.09), rubber,
                     rotation=(90, 0, 0))
    kit.cylinder("bentGun", 0.025, 0.45, (0.3, 0.05, 0.4), burnt, rotation=(0, 70, 25))
    kit.box("loosePlate", (0.22, 0.16, 0.02), (-0.5, -0.3, 0.02), rust, rotation=(0, 0, 30))
    kit.box("scrap", (0.1, 0.12, 0.03), (0.55, -0.35, 0.02), burnt, rotation=(0, 0, -20))
