# Designing for three dimensions

## Context

The first games draw two-dimensional sprites that are rendered from
three-dimensional models. Later we also want to build strategy games
with a real-time three-dimensional view on the same engine. If the
simulation assumed sprites or screen pixels, that step would force us to
rewrite the simulation, the game data and every mod.

## Decision

Positions in the simulation are three-dimensional. Every entity has
fixed-point x, y and z coordinates measured in world units, and terrain
height is part of the simulation. A game that does not need height can
simply keep its terrain flat.

The direction an entity faces is stored as a fixed-point angle. The
sprite renderer turns that angle into one of the directions it has
pictures for, while a three-dimensional renderer rotates the model by
the angle directly.

The simulation does not know how it is drawn. After each tick it
publishes a read-only description of every entity, which says where the
entity is, which way it faces, what it is doing and how it should look.
Renderers read only this description. The sprite renderer and a future
three-dimensional renderer therefore share one interface and can replace
each other.

The camera is a separate component. The first camera looks down on the
map from a fixed angle, and a later one can be a rotating perspective
camera. Picking a point in the world with the mouse is the camera's
task, which it performs by casting a ray against the terrain.

The models in Blender are the primary art. Sprites are rendered from
them, and the models are kept as source assets so that a
three-dimensional game can use them directly.

The simulation and the renderer use different kinds of numbers. The
simulation uses only fixed-point values and is fully deterministic. The
renderer uses floating-point values for matrices and the camera. Data
always flows in one direction, from the simulation to the renderer.

Route finding is prepared for height as well. Its grid stores the height
and slope of every cell, and units that fly have an altitude.

## Consequences

A two-dimensional game pays a small price for this design, because its
positions carry a z coordinate and its sprites need a mapping from
angles to directions. In return, a three-dimensional game later only
needs a new renderer and a new camera. The simulation, the game data and
the mods stay as they are.
