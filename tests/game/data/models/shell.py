"""The tank's shell, which the renderer draws in flight along its heading.

Lengths are in cells, which are the world units of the engine. The shell
faces east, along the x axis, and its origin lies on the ground beneath its
middle, so the render's shadow falls right under it; the renderer draws the
shadow on the ground beneath the flying shell and the shell at its height.
It is drawn larger than a real shell, so it reads at the game's scale.
"""

import modelKit as kit

# The shell floats this high over its origin, just clear of the ground plane.
LIFT = 0.1


def buildModel():
    """Builds the pointed body, the driving band and the glowing tracer at its base."""
    steel = kit.surfaceMaterial("shellSteel", (0.32, 0.31, 0.27), roughness=0.4, metallic=0.6)
    brass = kit.surfaceMaterial("shellBrass", (0.62, 0.45, 0.16), roughness=0.35, metallic=0.8)
    tracer = kit.lampMaterial("tracer", (1.0, 0.62, 0.25), 6.0)

    kit.sphere("body", 0.07, (0.04, 0.0, LIFT), steel, scale=(2.4, 1.0, 1.0))
    kit.cylinder("band", 0.074, 0.05, (-0.06, 0.0, LIFT), brass, rotation=(0, 90, 0))
    kit.sphere("tracer", 0.05, (-0.14, 0.0, LIFT), tracer, scale=(1.4, 1.0, 1.0))
