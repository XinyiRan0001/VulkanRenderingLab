# Current character asset



The workbench uses `assets/models/character/final.glb`. Animated mirrors starts with `walking`; Rough reflections retains the `Hello` pose at 0.50 seconds for its comparisons. The leg-IK and rough-reflection launch scripts also load the new asset. The original `character.glb` remains available for historical benchmark and test fixtures.



## Import checks



- glTF 2.0 with embedded buffers and textures; no external resources required.

- 149 nodes, one skin with 132 joints, 17 primitives and 8,920 vertices.

- Joint names and ordering match the original character.

- 26 animation clips, including 13 zero-duration object Action clips. These static clips are retained as exported and can clutter the animation selector.

- Authored clips include `walking` (1.875 seconds), `walkingEntry` and `walkingIdle` (both approximately 2.083 seconds). The old `Guide` clip is absent.



## Walking behavior



`walking` is an in-place animation: the root has no horizontal displacement. It can provide the base pose for controller-driven locomotion. The Character locomotion showcase now blends Idle and walking and advances walk phase from actual movement distance. Its separate procedural mode retains the existing foot planning and IK setup; authored mode now offers optional experimental foot locking and IK, disabled by default.



The walking loop has a seam in the exported poses: the largest first/last local rotation difference is approximately 45.35 degrees at skirt joint `Hem.B.002.L`. Root translation differs by approximately 0.00020 model units. Foot-contact proxy positions also differ between the first and last frame by approximately 0.46 (left) and 0.65 (right) model units. The authored animation has been preserved; review the skirt's first/last keys in the authoring tool before treating the clip as a seamless loop.



## Verification



Run `tools/verify-final-character.ps1` after building Release. It checks the new asset with the animation-rig, leg-IK and locomotion CPU tests, GPU skinning, ray-query updates across a 120-frame walking run, the entry/idle clips, the default workbench and rough-reflection comparisons. Vulkan validation and synchronization checking are enabled for the rendering checks.



The import passed these checks and all 23 CTest tests. Captures and logs are written to `build/final-character-validation` by default.



## Authored locomotion calibration



`AuthoredWalkingTests` can write a 121-sample sole-proxy trajectory CSV when given an output path as its second argument. Proxy points are calibrated from rigid shoe vertices in Idle; they are not full sole collision geometry. The inspected clip has an approximately 0.09-unit downward excursion below the Idle reference ground and nonmatching endpoint foot poses, so a reliable stance schedule has not been established. Do not treat the clip as a seamless cycle or the proxy as a validated ground contact.



The initial reference speed is 1.25 model units per animation second, an approximate median of backward proxy motion during low-foot samples, not a measured root-motion speed. Adjust it in the workbench. At movement speed v, clip time advances at v/referenceSpeed; phase freezes when travel stops and the pose blends back to fixed Idle. The original root bob, arms and skirt animation are retained. There is no procedural pelvis or leg correction in authored mode. `walkingEntry` and `walkingIdle` are not automatically used as transitions.



Run `tools/verify-authored-walk.ps1` for the authored locomotion CPU checks, trajectory CSV and a 145-frame GPU/workbench run covering movement, pause/resume, switching to procedural IK, reset and leaving/returning to the scene. CPU tests also cover phase wrapping, local-pose preservation, stopping, 30/60/120 Hz consistency and snapshot restoration.



Surface-normal verification reconstructs normals on the CPU from the GPU-deformed positions actually consumed by the normal shader. Those positions and previous positions remain independently checked against CPU skinning with the original tolerances. This avoids amplifying tiny skinning-rounding differences into false failures on small triangles; the normal-error threshold is unchanged.

Motion-vector reference sampling also requires a D32-depth match within 2e-7 and selects the nearest triangle without an artificial depth tie offset. This prevents nearby static geometry from being attributed to a character triangle; the 0.05-pixel motion-error threshold is unchanged.



The workbench's **Loop inspection** tools can trim the sampled source interval without editing this asset, preview it in place, pause/scrub its exact endpoints and plot both sole-proxy trajectories. See the [workbench instructions](workbench.md#inspect-a-walking-cycle). Trimmed intervals still need full-body visual review; small foot endpoint gaps alone do not prove a valid gait loop.



The [cycle analysis](walking-cycle-analysis.zh-CN.md) subsequently found that **0.416666667–1.875 seconds** closes the full-body pose. This is now the Character locomotion showcase default; the full-clip seam measurements above remain valid for the original 0–1.875 interval. Endpoint velocities and the Idle-ground proxy discrepancy still need attention. The GLB is unchanged.



## Contact calibration measurements



The contact inspector now samples CPU-skinned foot-subtree vertices, including toe animation and morphs. This differs from the fixed sole proxy used in the earlier loop report: proxy paths are useful for seam comparison but are not exact shoe geometry.



On the selected cycle, default DQ-mode shoe samples range approximately from **-0.113723 to 0.011346** on the left, and **-0.111872 to 0.005597** on the right (rig/model units). Idle's reference is about **-0.065720**. The initial left draft support window has sampled heights spanning about 0.073 units, and the right about 0.058 units. No single constant reference makes all samples in these draft windows stationary on a plane; both the schedule and source motion need visual review before foot locking.



The default reference offset remains zero. Labels are disabled until explicitly enabled. Initial timing windows are editable hypotheses from foot travel, not ground-contact detection. The inspector can test a lower-envelope reference, and calibration by itself does not reposition geometry. Explicitly enabling authored foot locking uses this reference for IK targets. Raw phase/height samples are archived in [walking-shoe-samples.csv](animation/walking-shoe-samples.csv).


Snapshot review also checks that rejecting an invalid authored state leaves the existing gait mode and pose unchanged; clip lookup and state validation now finish before applying restored state.
