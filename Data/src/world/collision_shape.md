# Model-derived collision profiles

`collision_shape_default = Data/Collisions/Tiger.collision` defines the base
profile for all vehicle states. Optional `collision_shape_wait` and
`collision_shape_fire` profiles override it in their respective states and
require a valid default profile. Older scripts can still use `collision_shape`
or `collision_shape_normal` for the default profile. Absence, empty input or
`0` preserve the existing radius/coll_* path. Unsupported actors, a missing or malformed file, or changed
visual scale/rotation retain that same fallback.

A valid profile replaces the physical vehicle body for movement, vehicle
contacts, projectile direct hits, MGUN and laser traces. The original spheres
remain available for fallback. Terrain support, forces, steering, damage and
weapon effects keep their existing gameplay paths. The new service queries and
corrects those actors; it does not integrate a second rigid-body simulation.
Movement queries respect the existing exact-world and unit-collision flags.
AoE and proximity triggers keep their separate existing logic.

Weapon prototypes (`new_weapon`) accept `collision_shape` too. The projectile's hulls then replace its physical
spheres for direct unit hits only: they are swept against the target's hulls, or against the target's
spheres when the target has no profile. Terrain, building and weapon-vs-weapon impacts keep their
existing logic.

Gun/flak and Robo prototypes also accept profiles. Guns keep their native
mounting position and aiming rotation; the shared solver moves an approaching
vehicle, not the gun. Native Robo guns are excluded from contacts with their
own host and sibling mounts. Robo movement uses the shared shape sweep instead
of its legacy physical sphere probes, retaining the height controller, recoil
attenuation and building-impact damage. Its mounted guns are placed again after
the shared correction. Without a valid profile the native Robo path is unchanged.
Robo contacts with other height-controlled bodies separate in XZ; they do not
lift the host to escape a grounded vehicle. Side recoil uses the actual contact
normal. Compound Robo overlaps use one outward body direction across touching
parts, avoiding contradictory leaf corrections around an embedded ground unit.
Explicit Robo placement resets the swept pose, including native mounts,
so beam relocation does not collide along the old-to-new teleport path. When a
shape corrects the native idle bob, its existing height reference follows the
accepted position instead of requesting the old altitude again next frame.
The hover probe retains its authored height, but raises its effective clearance
when the rotated hull's lower support and skin would otherwise reach the ground
before the native ascent trigger. Profile-free actors retain the original probe.

Motion bounds are reused per convex part and unchanged poses retain their query
bounds within the frame. Direct contact queries reject disjoint object bounds
before entering Bullet. F10 projects each authored vertex once and draws each
authored edge once; its cached edge list is derived from the validated faces and
does not change the profile format or physical geometry.

Profiles contain a union of convex hulls generated offline by Studio from the
structural parts of the normal model. They preserve a concavity by splitting it
into multiple hulls. Turrets stay in their authored pose, rotors and effects are
excluded explicitly, and texture animation alone does not remove a solid part.
This is a controlled geometric approximation, not a collision test against every
render triangle. Regenerate the profile after changing the model.
Studio lists disconnected components inside a single SKLT, including planar
surfaces, so the author can explicitly exclude a rotor or effect that shares
its skeleton with the body. Source T-junctions are split on the existing surface;
simple planar boundary loops can be capped on their existing perimeter. All
repairs and any remaining open/non-manifold topology are reported before CoACD
automatic preprocessing. Generated hulls must still pass the closed/convex checks.
CoACD's adjacent-face extrusion uses a normalized margin of 0.001 on internal
cuts to close numerical seams; it does not apply an overall collider margin.

## Format, version 1

```
begin_collision_shape
version = 1
source = Tiger_Set1
source_hash = <SHA-256 of selected source geometry and component identifiers>
asset_set = 1
scale = 1_1_1
rotation = 0_0_0
begin_hull
vertex = x_y_z
face = i_j_k
...
end
...
end
```

Faces are zero-based triangles. A profile has at most 64 hulls and each hull has
4–128 vertices, closed faces, finite bounded coordinates, nonzero volume and
convexity. Invalid profiles are rejected as a whole. Studio does not silently
truncate hulls or vertices to fit these limits.

`asset_set` is optional and records the SET used to generate the profile;
zero/absence means a standalone BASE/3DS source. It does not restrict runtime
use to that SET: texture changes share the same model collision. Vertices
already include visual scale and rotation in actor-local coordinates. The
runtime checks the metadata and applies only the actor transform and the existing
body anchor. `source_hash` records provenance; the runtime does not compare it
with the current render mesh. Profiles are cached until level teardown.

The engine's virtual filesystem is reused. Its historic extension mapping keeps
an explicit exception for `.collision`, preserving the full modern extension.
No save/replay format is extended. Saved vehicle modifications are applied on
top of the prototypes from the normal data load.

## Runtime and validation

Bullet 3.25 Collision/LinearMath (vendored, zlib licence) provides the broadphase,
GJK/EPA convex contact and continuous convex casts. Hull-to-hull contacts verify
the full support depth and refine degenerate normals against cached hull faces.
This avoids the expensive full edge-pair SAT contact search without inflating or
simplifying the hull surface. Shared profiles cache these face directions once;
loading does not rebuild a second polyhedral triangulation.
The runtime indexes live cell occupants, uses swept actor bounds across sectors,
and compares old/current poses for fast motion and rotation. LEGO and prepared
filler skeletons are copied into cached triangle meshes; changes to vertices or
topology invalidate those entries.
Whole-sector LEGO geometry is cached and queried once per building, even though
the old 300-unit grid returns it from nine interior cells. Supported ground controllers use
a separate cached mesh that omits walkable faces (`B >= 0.6`, the existing tank
support rule); their original ground controller owns height and tip.
Aircraft keep the full terrain mesh even after LAND, so gradual levelling cannot
rotate their lower parts into the floor. Heli, UFO and all Flyer variants share
`MaintainIdleGroundSupport`: shaped aircraft retain their accepted hull pose;
profile-free actors retain the original centre-ray height correction. A live
shaped actor lands on its real hull contact, rather than an unrelated legacy offset.
Planes with a hull also sweep gently down while landed, in both AI and player
control, so a disappearing roof lets them settle on the surface below.
`Scene::RestingOnTerrain` skips that sweep for 100 ms after it found support and
the pose has not changed: a vanished roof is noticed within 100 ms, not at once.
Falling wrecks are outside the live shape scene and retain the native ground ray
in `CrashOrLand`, including their original impact, sound and death progression.
Walkable triangle contacts clear an intersecting hull above the full support
plane; they never choose the shorter exit down through the floor. Walls and
steep faces retain their existing response.

The response stops a crossing movement, projects the remaining displacement
along contact planes with up to four sweeps, removes entering velocity
and resolves penetration planes with up to eight passes. Real CCD contacts are
retained until the shared gameplay update so stopping at the contact skin does
not lose unit collision damage. Damage is invoked at most once per actor frame.
Once a blocking hit is known, later terrain-part sweeps only search up to that
time. Unit-part sweeps also reject disjoint temporal bounds, skip stationary
poses and stop their search at the earliest known contact. These bounds include
rotation. The mesh BVH can then discard parts that cannot hit earlier, which
reduces the cost of detailed profiles without changing or dropping their geometry.
At contact, translation and rotation advance to the accepted continuous-cast
fraction. A blocked turn derives outward clearance from the contacting part's
vertices over the entire shortest rotation arc, including interior extrema.
That outward move is swept against all obstacles before the turn resumes;
a second wall can leave the turn partial. Clearance is limited to the vanilla
10-unit wall nudge per actor frame, and only the arc that fits that clearance
is accepted. Triangle selection includes the full angular sweep, rather than
only the final orientation's box. Grounded vehicles keep this clearance
horizontal. A touching corner cannot rotate through a wall, while a rotation away
from the surface remains free. Each update continues from its last resolved pose
instead of replaying movement already corrected by `Move`; `_old_pos` remains
the controller's movement history. Grounded tanks/cars keep their drive axis and
signed forward/reverse speed. A true 3D contact between two such units is resolved
using the convex parts' horizontal footprints, preserving their support height.
Their continuous contacts also use horizontal normals; collision fractions
do not rewind the support height already computed by the ground controller.
Squad parent links do not suppress contacts; physical gun/dummy attachments do.
After a penetration correction, candidates are refreshed at the corrected pose.
Terrain sweeps retain the hit triangle and use its actual face normal oriented
toward the casting part: a pure angular simplex cast can otherwise return an
inward normal and prevent the outward clearance of an offset hull.
Clearance and penetration corrections reuse the existing playable-box clamp;
the earlier clamp in `Move` does not constrain a later physical correction.
Only its horizontal bounds are reused: the movement-only viewer ground snap
must not change an airborne actor's altitude during a collision correction.
Blocking unit contacts notify the grounded tank/car AI. The physical correction
stays in this service, while the original wait/pass decision is shared with the
legacy collision path. Without that notification, a stopped shape sweep would
leave the AI driving into the same vehicle indefinitely. Player controls retain
the signed drive response and do not enter the AI avoidance state.
Dead plasma residues keep the existing pickup path and are not solid bodies.
World contacts carry their pre-correction velocity into the original landing
and recoil handlers. A non-viewer tank therefore still enters LAND when CCD
stops it just above the floor. Airborne impacts keep the vanilla reflected
velocity and attenuation; shape recoil retains the safe CCD pose instead of
restoring an old centre that may overlap after steering. Ground impacts project
that recoil onto the signed drive axis and notify the existing wall-avoidance
controller. Collision sound keeps the existing sound slot.
Unit contacts similarly retain their incoming velocity and are consumed once
per actor frame, before the original landing controller handles the floor.
Airborne units reuse the vanilla centre-to-centre recoil and attenuation, while
retaining the accepted shape pose. This lets nearby aircraft rebound and settle
instead of stacking. Vehicle impacts use the original `crashvhcl` sound slot 6;
world impacts use `crashland` slot 5. Grounded player tanks retain the original
forward/reverse cone and mass/traction shove, with the pushed path checked against
units and buildings. A displaced ground unit retains its LAND support state.
An impossible placement inside
solid geometry still requires adequate spawn space; no solver creates free space.

Direct projectile tests use the projectile's actual radius/coll_* volumes.
Target-class weapon tolerances remain on the legacy path. New contacts respect
the nearest world obstruction and reuse direct damage, armor penetration and
Deflect. MGUN retains its established unit multi-hit rule, and lasers retain
their damage/secondary targeting rules. F10 displays active hull edges in cyan
and contact normals in yellow, using the existing debug projection.

`tests/collision_shape_test.cpp` links production objects to probe convex and
mixed contacts, concavities, rotation, continuous motion, LEGO changes, the
vehicle parser and the real projectile collision method. Synthetic timings
reported there measure this service only, not total game FPS. Full gameplay,
multiplayer and replay behaviour need a real session before broad conversion.
The grounded regression uses the real Tiger profile with production tank `Move`
and support alignment, including signed reverse, tilted pairs and mixed legacy
contacts. Building fixtures include both LEGO and prepared filler skeletons;
missing fillers would measure warning-log I/O instead of valid terrain queries.
The movement-order regression invokes production tank `AI_layer3` toward a CELL
target, comparing free movement with legacy and testing a complete bypass around
an idle Tiger without interpenetration. The fixture supplies target propagation
and suppresses combat only; it is not a complete mission or pathfinding test.
The landing regression drops five real-profile Tigers and follows their movement
orders through the production controller. Building bypass fixtures use the real
world ray query for rectangular and sloped LEGO geometry at 20/100 ms steps.
AI Flyers with a valid profile also run a stuck watchdog (`ypaflyer_unstuck.cpp`): with an obstacle ahead and
almost no progress for 3 s, the plane reverses while climbing, then makes a wide climbing turn; a repeat within
12 s switches side and lengthens the manoeuvre (3 levels). Kamikaze charges, stunned planes and profile-free
planes never enter it. Probe: `tests/flyer_unstuck_test.cpp`.
Air Prism probes cover every wall, vanilla bounce attenuation, retreat and
simultaneous rotation/translation without undoing the accepted CCD pose.
The focused `--air-idle-landing` probe covers flat/sloped support, existing
penetration, idle stability and upward departure at 16/50/100 ms. It exercises
Heli, UFO and all four Flyer variants with real profiles, plus the Zeppelin
Robo hover path and profile-free support compatibility.
