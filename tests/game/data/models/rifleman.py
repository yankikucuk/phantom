"""The rifleman of the proving ground: a simple figure with a short walk cycle.

Lengths are in cells, which are the world units of the engine. The figure
faces east, along the x axis, and stands on its origin. Legs and arms hang
from pivots at the hips and shoulders, and the walk swings them about the
axis across the body.
"""

import math

import modelKit as kit

limbs = {}


def buildModel():
    """Builds the figure: legs, a shirt in the owner's colour, arms, a head and a rifle."""
    cloth = kit.surfaceMaterial("cloth", (0.2, 0.19, 0.14), roughness=0.8)
    skin = kit.surfaceMaterial("skin", (0.55, 0.36, 0.25), roughness=0.7)
    helmet = kit.surfaceMaterial("helmet", (0.16, 0.18, 0.12), roughness=0.5)
    metal = kit.surfaceMaterial("metal", (0.05, 0.05, 0.05), roughness=0.4, metallic=0.5)
    shirt = kit.houseMaterial("shirt", roughness=0.8)

    for side, offset in (("left", 0.045), ("right", -0.045)):
        hip = kit.pivot(side + "Hip", (0.0, offset, 0.2))
        kit.box(side + "Leg", (0.06, 0.055, 0.2), (0.0, 0.0, -0.1), cloth, parent=hip)
        limbs[side + "Leg"] = hip
        shoulder = kit.pivot(side + "Shoulder", (0.0, offset * 2.3, 0.355))
        kit.box(side + "Arm", (0.045, 0.045, 0.16), (0.0, 0.0, -0.075), shirt, parent=shoulder)
        limbs[side + "Arm"] = shoulder

    kit.box("torso", (0.11, 0.17, 0.17), (0.0, 0.0, 0.285), shirt, bevel=0.015)
    kit.box("belt", (0.115, 0.175, 0.025), (0.0, 0.0, 0.21), cloth)
    kit.sphere("head", 0.048, (0.005, 0.0, 0.415), skin)
    kit.sphere("helmet", 0.056, (0.0, 0.0, 0.435), helmet, scale=(1.0, 1.0, 0.7))
    kit.box("rifle", (0.28, 0.024, 0.032), (0.1, -0.06, 0.29), metal, rotation=(0, -12, 0))


def poseModel(animation, phase):
    """Swings the legs and arms through one step cycle while the figure moves."""
    swing = math.sin(phase * 2.0 * math.pi) if animation == "move" else 0.0
    limbs["leftLeg"].rotation_euler.y = math.radians(32.0) * swing
    limbs["rightLeg"].rotation_euler.y = -math.radians(32.0) * swing
    limbs["leftArm"].rotation_euler.y = -math.radians(22.0) * swing
    limbs["rightArm"].rotation_euler.y = math.radians(10.0) * swing
