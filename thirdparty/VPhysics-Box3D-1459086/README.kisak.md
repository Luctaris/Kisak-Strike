# VPhysics-Box3D in Kisak-Strike

[VPhysics-Box3D](https://github.com/Asphaltian/VPhysics-Box3D) is vphysics reimplemented on
[Box3D](https://github.com/erincatto/box3d). It is written for the Source SDK 2013 interfaces; this copy is
ported to the CS:GO ones. `README.md` is the unmodified upstream readme.

| Part | Version | Licence |
|:--|:--|:--|
| VPhysics-Box3D | `1459086d5b22f30a0c213530e3838696fe984d42` | MIT (`LICENSE`) |
| `external/box3d` (unmodified) | `042be585b58d7eebcafecb287053d2448c116b06` | MIT (`external/box3d/LICENSE`) |
| `external/qhull` (unmodified) | as shipped by VPhysics-Box3D | qhull (`external/qhull/COPYING.txt`) |

Build with `cmake .. -DUSE_BOX3D_PHYSICS=1`. It takes precedence over `USE_KISAK_PHYSICS`.
Output: `game/bin/linux64/vphysics_box3d_client.so`, loaded by the launcher and the dedicated server.

## Changes from upstream

The folder layout is upstream's, so a newer version can be compared with `diff -r`. All source changes are in
`src/vphysics`; `src/compact_builder` is unmodified.

- `CMakeLists.txt` is Kisak's. Left out: upstream's build files, the Source SDK 2013 submodule, the tier0 stub
  (`src/tier0`), and Box3D's samples, tests and docs.
- Interfaces changed or added for CS:GO:
  - `IPhysics`: collision set ids are `uintptr_t`. `QueryInterface` calls the module's own factory, because
    `CreateInterface` can bind to another library's copy on Linux.
  - `IPhysicsEnvironment`: alternate gravity (client ragdolls, `cl_ragdoll_gravity`), `GetDeltaFrameTime`,
    `ForceObjectsToSleep`, `DestroyCollideOnDeadObjectFlush`.
  - `IPhysicsObject`: `SetUseAlternateGravity`, `SetCollisionHints`/`GetCollisionHints` (stored only),
    `SetSphereRadius`, `SyncWith`, `GetPredictedInterface` (always NULL), `RecheckContactPoints( bool )`.
  - `IPhysicsPlayerController::GetContactState`.
  - `IPhysicsCollision`: `VPhysicsKeyParserCreate( vcollide_t * )`, `CollideGetRadius`,
    `VCollideAllocUserData`/`VCollideFreeUserData`, `VCollideCheck` (does nothing), `TraceBoxAA`.
  - `IVPhysicsKeyParser`: `ParseCollisionRules`, `ParseRagdollAnimatedFriction`.
- Surface properties use the CS:GO `surfacedata_t`: `penetrationmodifier`, `damagemodifier`, separate walk/run
  footsteps, case-insensitive keys.
- `AngleMatrix`/`VectorTransform` in `conversion.cpp` are renamed `Box3DAngleMatrix`/`Box3DVectorTransform`
  (mathlib defines the originals), and one save/restore field uses CS:GO's single-offset `typedescription_t`.

Not supported: predicted physics (`cl_predictphysics`, off by default).
