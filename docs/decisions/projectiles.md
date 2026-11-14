# Projectiles

## Context

Until now every weapon hit its target at once. The owner decided how
projectiles work, as part of the work that followed the first part of
the seventh milestone.

## Decision

A weapon may name a projectile in its definition:

```lua
weapon = {
    range = 5, damage = 25, cooldown = 2,
    projectile = { speed = 12, arc = "ballistic", splashRadius = 0.8 },
}
```

The speed is in cells per second; the arc is `"straight"`, the default,
or `"ballistic"`; `homing` and `friendlyFire` are false unless they are
given, and a splash radius of none means the projectile hits its target
alone. A weapon without a projectile still hits at once, so older games
and their hashes stay as they were.

- **Flight.** The simulation keeps the projectiles in flight in a list of
  its own, in the order they were fired, and moves each by its speed every
  tick in fixed point, between the weapons and the damage. A projectile
  flies to the place its target stood when it was fired; a homing one
  follows its target while the target lives. Nothing on the way stops it.
  A ballistic projectile rises along an arc a quarter of its way's length
  high, which only the picture uses.
- **Landing.** A projectile without a splash damages its target only if
  the target still stands within its own radius of the landing, so a shell
  can miss a unit that drove on. A splash damages every entity whose
  outline lies within the radius, fully in the middle and less toward the
  edge, and spares the shooter's side unless the weapon allows friendly
  fire. The damage joins that of the tick's instant shots.
- **Events and sound.** A landing is the event `WORLD_EVENT_IMPACT`, at the
  place of the landing, with the shooter's type and owner; the audio plays
  the shooter's `impact` sound there.
- **Picture.** The renderer draws each projectile as a bright dot with a
  short trail, blended between the snapshots by its serial number, and a
  flash where one landed.
- **State.** Snapshots carry the projectiles, the state hash covers them
  when any fly, and saved games keep them in the second version of the
  simulation's section; a saved game of the first version loads with none
  in flight.

The proving ground's tank now lobs ballistic shells with a small splash.

## Postponed

- Craters that landings leave on the ground, which wait for runtime decals.
- Sprites for projectiles, rendered by phantomArt like the units.
- Projectiles that obstacles or cliffs stop.
