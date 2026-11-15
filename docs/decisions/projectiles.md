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
  flash where one landed. A projectile may name a sprite, as described
  below, and is then drawn from it.
- **State.** Snapshots carry the projectiles, the state hash covers them
  when any fly, and saved games keep them in the second version of the
  simulation's section; a saved game of the first version loads with none
  in flight.

The proving ground's tank now lobs ballistic shells with a small splash.

### Sprites

The owner then asked for projectiles drawn from sprites, as units are. A
projectile's table may name a `sprite`, which phantomArt renders from a
model and recipe in the models folder like any other; the art tool now
gathers the sprites of projectiles with those of entity types and props.
The renderer finds the sprite of each shooter type's projectile and draws
it in the facing nearest the projectile's heading, which it takes from
where the projectile was a tick before, at its height in the air, with the
shadow of the sprite's first part on the ground beneath it. The parts that
take the owner's colour take the shooter's. A projectile without a sprite,
or whose sprite the sheet lacks, stays a dot. The sprite only changes the
picture, so it stays out of the definitions' hash.

The proving ground's tank fires `shell`, a pointed shell with a brass band
and a glowing tracer, rendered in sixteen facings. `spriteTest` draws one
in flight and checks that the shell's pixels change the ground there and
that no dot is drawn.

### Craters

A projectile's table may also name a `crater`, a decal of the map's
terrain set, which the renderer lays where the projectile lands, turned by
a mix of its place and tick and as wide as the splash, or as the decal for
a projectile without splash. The renderer draws a crater only for a
player who saw the landing, so a crater appearing in the dark tells
nothing, and draws the newest 128 after the map's decals.

The craters belong to the picture, not to the simulation: they change
nothing in the game and stay out of the state hash, since keeping them in
the simulation would cost every replay and saved game its compatibility
for a look. At first the renderer kept them alone, so a loaded or joined
game started without them. Later (decision 56 of the project), the match
came to keep them in a crater log (`strategy/simulation/craterLog.c`):
after every tick it adds the impacts of the tick, each with the players
who saw it land, which is the same on every machine. Saved games keep the
log in a section of its own, `CRAT`, outside the simulation's, and a
player who joins a running game receives it with the game's state; each
player sees only the craters that player saw. The test game's shells
leave the terrain set's `crater`; `craterLogTest` checks the log,
`savedGameTest` its round trip and `renderTest` that a crater the viewer
saw darkens the ground and one it did not see does not.

## Postponed

- Projectiles that obstacles or cliffs stop. (Done in the ninth milestone,
  B4.)
