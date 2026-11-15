# Route finding

## Context

Route finding is the most common source of complaints in strategy games.
A hard limit on the size of a search, for instance, can leave units
standing still when their route is long. Large groups have to move
together without blocking each other, and the design must also work on
three-dimensional terrain later.

## Decision

Route finding is built in layers.

The map is a grid, and each game chooses the size of a cell in its
definitions. Every cell stores its terrain type, its height and its
slope.

Units belong to movement classes. The first classes are foot, wheeled,
tracked, hovering and flying units. For every class the Lua definitions
state what it costs to cross each terrain type, so a rule such as "only
infantry can climb these rocks" is written in data rather than in code.

Long routes are found with hierarchical A*. The map is divided into
clusters, and a search first looks for a route between clusters before
it looks for the route inside them. The links between clusters are kept
in a cache, and when a building appears or disappears, only the
clusters it touches are updated.

A group that heads for the same goal shares a single flow field, which
is computed only over the clusters along its route. On top of this,
local avoidance lets units flow around each other and keep their
formation. Local avoidance uses fixed-point numbers, so it is
deterministic as well.

Every tick has a budget for route finding. Requests wait in a queue,
and only a limited amount of work is done on each tick, so a tick never
takes too long. There is no hard limit on the size of a search. A long
route is simply completed over several ticks, and in the meantime the
unit already starts to move along the coarse route between clusters, so
it never waits idle. (The tenth milestone lets a waiting unit walk greedy
legs toward its goal instead, because it has no coarse route until the
planner reaches it; see tenthMilestoneSimulation.md.)

Flying units do not use route finding. They fly straight to their
target at their own altitude and avoid each other on the way.

## Consequences

The cluster cache and the flow fields need memory, and how much depends
on the size of the clusters. We will tune that size once the code
exists. The first version uses clusters of 16 by 16 cells, and
`thirdMilestoneFirstPart.md` records how much memory it needs and how fast
it is.
