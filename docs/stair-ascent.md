# Stair control and scripted ascent

Open **Stair ascent** in the workbench sidebar, or run:

```powershell
.\build\Release\VulkanRenderingLab.exe --workbench-stairs
```

**Walk + stairs** is the default. Camera-relative arrow keys request movement across reachable surfaces, without a designated entrance or a required heading. The isolated manual controller and scripted replay remain available. The earlier entrance-based controller is retained for historical regression recordings, described later in this document.

## Free terrain walking

On flat ground, movement uses the existing authored `walking` gait and its start/stop planner. When approaching solid course geometry, the controller transfers the actual contacts and incoming velocity into a surface-based placement planner. A short pose blend runs while the first placement advances; it does not stop/gather the ground gait before entering the stairs. The first landing continues the airborne foot forward. Regular placement timing follows the authored phase interval; tread stride is shorter, while flat ground and the platform retain the source stride. This works across the width of the stairs, with diagonal approaches and access from the low tread's sides. A completed ground exit returns to the authored gait; it does not use `walkingEntry` or `walkingIdle`.

Each placement searches the ground patches and tread rectangles shared with the rendered course definition. A rotated envelope of all shoe vertices must fit inside a patch with a margin. The next foot is planned relative to the planted foot, with limits on step length, support separation and crossing the leg chains. Landing height is at most one riser above or below the support foot; the trailing foot may move two risers in a normal alternating stride. High side walls and large drops therefore do not become walkable just because they have a top surface.

Steering is accepted on every surface, including intermediate treads. Sharp direction changes use successive foot placements with bounded heading changes instead of rotating planted shoes in place. Release finishes the committed placement, then gathers the trailing foot onto the supporting tread when a safe placement fits. It does not hold a split-level stride indefinitely. The complete authored walking skeleton is the base: pelvis, legs, arms, hair and garment share one phase. Foot advance and lift follow source curves, with smooth swept-footprint clearance envelopes around risers. Two-bone IK adapts the contacts, preserving and smoothing the source knee bend direction. Complete deformed shoe vertices and triangles are checked again after IK. This remains kinematic adaptation, without motion matching or physical balance.

Surface patches currently describe this known course. Arbitrary imported meshes, jumps, climbing high walls, cloth collision and a whole-body collision capsule are not implemented. Tight turns can be blocked when the complete shoe cannot fit a supported patch. The former painted entrance markers have been removed.

`TerrainLocomotionTests` covers offset ascent, stops, turns, descent and snapshot reconstruction at 30/60/120 Hz. `TerrainEdgeTests` covers both low-tread side approaches, a blocked high wall, diagonal entry and reversal on intermediate treads with linear and dual-quaternion skinning. Render the same terrain controller with:

```powershell
.\build\Release\VulkanRenderingLab.exe --workbench-stairs-review --review-terrain-walk --review-view rear-oblique --review-keyframes --review-skinning-only --frames 2400 --width 1280 --height 800 --capture build/terrain-walk/oblique
```

The motion CSV, selected frames and GPU skinning diagnostics are emitted alongside the capture. Automated inputs verify the controller and rendered skinning; they bypass UI keyboard capture and do not certify real keyboard routing or the naturalness of every movement.

Run `python tools/analyze-terrain-walk.py build/terrain-walk/oblique --frames 2400 --authored-walking` after the recording to check completion, planted-foot gap, full shoe clearance, ankle reach, GPU skinning verification and Vulkan validation. These checks include supporting feet, rather than accepting a collision correction that simply lifts the shoe above its intended tread.

### Whole-body transitions and standing balance

`final.glb` lists many children before their parents. Transition blending therefore composes local transforms by visiting each parent first; iterating the imported node array directly can attach a child to its parent's destination transform instead of its blended transform. This breaks the body and garment hierarchy during entry, exit and the next walking start, even when the shoes remain above the terrain.

Standing preserves the hip-to-ankle offset of the original `walking` frame 0 (approximately 0.172 model units), rather than forcing the pelvis directly over the ankle midpoint. Ground height is calibrated from that same source pose. Complete-shoe fitting can change ankle targets after the initial IK solve, so the final targets also recheck both legs' reachable radii with one shared pelvis height. This prevents diagonal reversals from forcing an ankle beyond the leg's reach.

`TerrainBodyTests` exercises ascent, a sustained platform stop, descent, ground stopping and another start/ascent. It checks attachment lengths, source cadence and equality of non-leg local transforms to the shared authored sample. Standing hip offset must remain within 0.04 model units of the original walking reference. These checks complement clearance and GPU skinning comparisons: agreement between CPU and GPU skinning alone does not establish that the CPU pose is valid.

The rendered full-body route adds a lateral start after returning to ground:

```powershell
New-Item -ItemType Directory -Force -Path build/terrain-body-fix | Out-Null
.\build\Release\VulkanRenderingLab.exe --workbench-stairs-review --review-terrain-body --review-view side --review-keyframes --review-skinning-only --frames 2400 --width 1600 --height 1000 --capture build/terrain-body-fix/side
python tools/analyze-terrain-walk.py build/terrain-body-fix/side --frames 2400 --authored-walking
```

### Release during descent and continuous entry

`TerrainReleaseTests` releases both legs at three swing phases at 30/60/120 Hz, with an additional dual-quaternion pass at 60 Hz (24 cases). It requires both feet to settle on the same tread, a short fore/aft stance, the authored standing hip offset, grounded shoes and a full-model vertex comparison against raw `walking` frame 0 in a common body frame. This catches the previously missed case of releasing halfway down, rather than only stopping at the platform or after the ground exit. The test also checks that entry has no stationary handoff and that the rendered pelvis does not pull backward.

Shoe collision fitting can move the final ankles away from their planned positions. During gathering, body placement therefore follows those final ankles while preserving the source standing offset, followed by a shared reach solve and shoe recheck. Standing height recovers after the swing's reach margin relaxes. Horizontal body paths retain incoming velocity and connect consecutive placements with matching endpoint velocities; entry no longer spends a tick solely changing controllers.

Record the specific middle-of-descent release, continue downstairs, then start laterally:

```powershell
New-Item -ItemType Directory -Force -Path build/terrain-stop-fix | Out-Null
.\build\Release\VulkanRenderingLab.exe --workbench-stairs-review --review-terrain-stop --review-view side --review-keyframes --review-skinning-only --frames 2400 --width 1600 --height 1000 --capture build/terrain-stop-fix/side
python tools/analyze-terrain-walk.py build/terrain-stop-fix/side --frames 2400 --authored-walking --descent-stop
```

## Scripted replay and inspection

The sections below describe retained legacy/manual diagnostics. Their neutral-leg construction and independently fitted arm phase do not apply to the default **Walk + stairs**, which preserves one full-body authored phase. An arm-position sign statistic from a generated gait is not used to retime the original arms independently.

The fixed course has four treads, each 0.16 model units high and 0.56 deep. The tread depth was increased after complete-shoe measurements showed the old 0.42 depth was shorter than the roughly 0.467-unit shoes. A shared course definition drives geometry and sampled shoe clearance queries. The controller plans five alternating foot movements: four ascending landings, then bringing the trailing foot to the top tread. The approximately 4.50-second replay settles into Idle at the top. Replay / IK on and Replay / IK off restart the same planned body path for comparison.

This is a deterministic prototype, not navigation or automatic adaptation of the walking clip to arbitrary stairs. The upper body uses the authored walking cycle. The leg chains and toes start from neutral Idle geometry; two-bone IK follows prescribed shoe contacts. Foot orientation starts neutral; optional forefoot-pivot heel rise is described below. Horizontal travel starts after lift-off and finishes before landing, with a quintic interpolation. A polynomial vertical arc has zero endpoint velocity. The foot lands during the first 72% of a step; the body follows a continuous cubic trajectory across the complete step rather than waiting for the final 28%. Pelvis height is limited by both legs’ reachable radii rather than a fixed whole-ascent crouch. Knee poles point forward in course coordinates. Upper-body authored locals and neutral-leg locals are composed through the parent hierarchy, preserving hip attachment and segment lengths. This preset is specific to final.glb.

CPU checks sample the full ascent at 30, 60 and 120 Hz, including shoe-vertex clearance against the tread height field, contact error, forward knee bend, preserved hip attachment and leg lengths, reachable targets, pause, snapshot restoration and static convergence. Clearance is a sampled geometry check, not continuous triangle collision. The scripted replay does not handle input-driven navigation; the manual mode below adds bounded ascent, top-landing turns and forward/backward descent. Mid-stair turning, arbitrary terrain, cloth contact and whole-body balance remain outside this prototype.

The automated renderer entry is `--workbench-stairs-test` (540 frames by default). It complements the CPU checks with actual GPU skinning and scene construction. Source animation data and the existing flat-ground scene remain available separately.

Run `./tools/verify-stairs.ps1` after a Release build to reproduce the CPU checks and Vulkan-validation replay, including AO resource rebuild and a window resize mid-ascent. Outputs are written under `build/stairs-validation`.

## Side-view inspection

Use **Side view** to frame the lower-body motion and enable **Leg bones through mesh**. The overlay contains only pelvis-to-hip, thigh, calf and ankle-to-target segments with joint crosses; it stays visible through the skirt. It intentionally excludes garment and hair chains. **Overview** returns to the presentation camera.

Playback supports 0.1–1.0x speed, an absolute 0–course-end timeline and forward/backward 1/60 s steps. Seeking and stepping pause playback. The **Foot move** selector (0–4) and Lift / Land / Transfer buttons jump to repeatable markers. Phase, planned support/swing side, knee flexion and sampled sole clearance are displayed together. These labels describe the scheduled motion, not measured support forces or physical balance.

Launch paused in the inspection view with `--workbench-stairs-inspect`. Add `--stair-inspect-move 2 --stair-inspect-phase 0.65` to open a particular instant. The verification script saves `lift.png`, `land.png` and `transfer.png` for the third foot movement. Its inspection replay checks pause, frame steps, slow-motion clock progression and rebuild persistence. CPU checks compare direct seeking against sequential playback at 30/60/120 Hz and require reversible stepping without accumulated pose error.

Use the side view to assess thigh lift before forward travel, foot arrival before body transfer, and the support leg's extension during pelvis rise. Clearance and bone-length tests alone do not certify natural motion. Physical force/balance estimation and cloth collision remain outside this prototype.

### Historical, slow-timing inspection finding: flat-foot ascent was not accepted

The third foot movement provides a repeatable counterexample. At 3.512 s (lift), knee flexion is approximately L 19.9 / R 65.3 degrees; at 4.310 s (landing), L 65.5 / R 46.0; at 4.604 s (transfer), L 59.7 / R 19.9. The leading left knee extends by only about 5.8 degrees between the latter markers while the trailing right leg extends substantially. The side overlay also shows that the trailing shoe remains flat. The existing flat-foot targets restrict pelvis rise rather than providing a heel-rise/forefoot-pivot push-off.

These measurements document a remaining kinematic limitation, not a pass. The next gait correction should model trailing-heel rise and the forefoot support pivot, then recheck leading-leg extension, pelvis progression, foot clearance and continuity through lift-off. Increasing root height alone would compensate by stretching or clamping the trailing leg.

## Forefoot pivot and heel-rise correction

**Forefoot pivot / heel rise** now compares flat-foot and rolling-foot targets at the same inspection time. Changing it pauses playback; replay keeps the selected mode. Push off jumps to the late-transfer marker. For repeatable image comparisons, add `--stair-flat-foot` to the paused inspection command.

A fixed low forefoot vertex is selected from the aligned Idle shoe samples. Once the leading foot has landed, the trailing foot rotates up to 24 degrees around the course's lateral axis. Its forefoot target keeps the same horizontal position. The rotated sole envelope is kept above the tread; this can adjust the sample's target height if another sole vertex lies lower. The following swing starts from the same heel angle and retains it during initial lift, then relaxes it with a quintic curve during early forward swing. The final standing step does not roll the other foot again. This is still a prescribed kinematic contact, not force estimation or toe-joint biomechanics.

The pelvis reach calculation uses the rolled ankle target as well as the foot solver. Before the cadence revision, at the third movement's late-transfer marker (4.772 s), the same-time flat/rolling comparison gives leading knee flexion of approximately 69.8 / 46.1 degrees and a pelvis-height gain of about 0.142 model units. This corrects the previously blocked rise; it is not a whole-motion naturalness certification.

Diagnostics separate ankle-target error, forefoot-target error, planned foot contacts, heel pitch and heel clearance. The generic CPU `error` field now measures ankle-target error; `pivotError` independently measures the selected skinned forefoot sample. Tests check preserved bone lengths, sampled clearance, horizontal forefoot stability during heel rise, actual heel world-height increase, pelvis rise, and ankle-transform continuity at each toe-off/swing boundary at 30/60/120 Hz. Heel clearance against the local height field can jump when an overhanging heel moves above the next tread; world-height change is used for the heel-rise regression. The verification script exports `push-off.png` and `flat-foot.png` at the same timestamp for comparison.

## Cadence and body travel

The initial 1.4-second-per-foot script was too slow and held most pelvis progression until after landing. Step duration now comes from half of the selected authored source cycle: `(1.875 - 10/24) / 2`, about 0.729 s. Steady horizontal body progression is governed by tread run / step duration (about 0.576 model units/s), rather than a separate arbitrary speed. Cubic Hermite interpolation through the landing-midpoint waypoints gives a continuous forward/upward pelvis target across step boundaries. Both-leg reach constraints and forefoot roll still determine admissible elevation.

Use normalized inspection move/phase arguments for reproducible captures when cadence changes. Earlier absolute timestamps and inspection measurements above document historical timing; they are not current marker times. This remains a prescribed kinematic ascent, not validation of natural gait or general stair navigation.

## Continuous-review correction: toe-off no longer pulls the pelvis down

Fixed-world-side-view recording exposed a defect missed by bone-length and target-error checks. The old early-swing ankle return removed heel-rise height before the foot had lifted or advanced enough, making the two-leg reach ceiling pull the pelvis down. At 60 Hz, the largest downward frame change was about 0.0415 model units (2.49 units/s).

The swing now begins forward progression with the same quintic phase as its lift, instead of holding X for the first portion. Heel rise is retained through the initial lift and returns to neutral over phase 0.14–0.32. Coordinating the ankle with the moving foot reduces the same preset's maximum downward change to about 0.0039 units/frame (0.237 units/s at 60 Hz). CPU tests at 30/60/120 Hz enforce a 0.5-unit/s reference descent envelope alongside existing clearance, reach, bone-length and toe-pivot checks. This is a preset regression limit, not a general human biomechanics bound.

`tools/record-motion-review.ps1` records complete 1x walking/stop and ascent videos. `tools/analyze-motion-review.py` checks trace completeness, paired body paths, grounded clearance and abrupt stair descent. Flat-ground stopping now has a separate landing/gather/settle plan described in `character-asset.md`; these stair checks do not certify whole-motion naturalness.

## Arm/leg phase correction

The stair foot planner and the original walking clip did not share the same swing timing. Applying the original upper body at an unshifted half-cycle clock could therefore produce same-side arm/leg lead during ascent. Arm phase is now fitted against the actual alternating stair swing schedule, and only arm-subtree local transforms use that shifted sample; torso, head and garment timing are not shifted wholesale.

Hand endpoints are resolved by ancestry under UpperArm.L/R. In this asset, Hand.R belongs to the left upper-arm chain and Hand.L to the right, so hand suffixes alone give the wrong side. Regression checks use chain membership and require contralateral lead during dominant leg-separation portions of both left and right steps. Seeking and snapshot restoration recompute the same clip-derived phase calibration.
## Manual stair control

The Stair ascent showcase starts in **Walk + stairs** mode, approaching from flat ground. **Manual up / down** selects the isolated stair controller described here. In isolated control, **Up** walks forward and **Down** walks backward relative to the character's facing. At the bottom facing uphill, Up climbs. At the top, hold **Left/Right** to turn in placed-foot steps; once facing downstairs, Up descends forward. Space pauses the whole controller. Replay / IK selects the original scripted ascent. Scripted timeline controls are disabled during manual control.

Input requests a discrete placement on a tread rather than advancing the old ascent timeline. A committed swing finishes on release, then the trailing foot closes onto the same tread. Reversal waits for landing and first returns to the support foot's tread, so it cannot skip a riser. At either end, both feet gather onto the boundary landing instead of continuing off the course. Descent uses its own lift, edge-crossing and lowering schedule; it is not reversed ascent playback.

The controller queries the same four-tread height surface as rendering. It lifts the shoe before horizontal motion and lowers it after clearing the riser; ankle targets include the shoe envelope. The body moves between support midpoints, delays lowering during descent and respects leg reach. This is kinematic placement on a known course, not physical balance, general navigation or arbitrary terrain traversal. Manual mode uses flat shoe bases; the scripted forefoot-roll diagnostic remains available in replay.

### Continuous walking at the bottom

The following continuous-control subsections describe the retained **historical entrance-based controller**, used by `--review-continuous-stairs`, `--review-free-navigation`, `--review-platform-walk` and `--review-handling`. They are not the default interactive **Walk + stairs** mode; see [Free terrain walking](#free-terrain-walking) above. Green entrance markings mentioned in these historical recordings have since been removed.

**Walk + stairs** starts 1.8 model units before the course, using the existing authored `walking` gait with ground-contact adaptation. Arrow keys provide camera-relative planar movement throughout this mode. Walk freely around the shared ground and staircase; face the green bottom corridor and move toward it to enter. On the treads, input is projected along the stair direction. The final placement transfers to free upper-platform walking; face the upper opening to descend. Moving downstairs returns to free ground walking. Reset retains continuous mode, while Manual up / down and Replay explicitly select the independent diagnostics with their original inputs.

The controller has Ground, Approach, Entry, Steps and Exit states, shown in the workbench and included in snapshots. Approach completes the existing landing/gather stop before transferring the actual feet, body position and incoming local transforms. A 0.35-second pose transfer leads into short floor placements capped at 0.5 units each, then the first riser. Descent gathers onto the floor and places each foot 0.4 units farther from the edge before transferring back to the authored start/stop planner. This reserves room for the complete shoe as the knee bends again. The character is not reset to the stair origin at either boundary.

The complete deformed shoe is also checked after the continuous ground start/stop and foot-lock solves, including vertices with mixed calf weights. This strengthens this course mode's ground contact without changing standalone walking calibration. Source keys and skin weights remain unchanged; the authored ending poses `walkingEntry` and `walkingIdle` are excluded from locomotion. Entry deliberately brakes and adjusts the stride; this is an automatic fixed-course connection, not a full-speed gait-phase-preserving terrain solver.

`ContinuousStairTests` checks the full approach/ascent/turn/descent/ground route at 30/60/120 Hz with linear skinning and at 60 Hz with dual-quaternion skinning. It independently clips the actual shoe triangles against the course, checks frame displacement, pause behavior, deterministic snapshot continuation, and stopping after exit. Twelve additional branches release or reverse during approach, entry transfer, entry floor placement, exit floor placement, exit transfer and the resumed ground start. Invalid transfer snapshots and reset/mode switching are covered too.

```powershell
ctest --test-dir build -C Release -R ContinuousStairTests --output-on-failure
./tools/verify-continuous-stairs.ps1
python tools/analyze-continuous-stairs.py
```

The native harness records 1,800 frames each from side and front, with 16 keyframes per view, Vulkan validation and GPU skinning verification on every frame. CSV fields `continuous_stairs`, `stair_travel_stage`, `stair_entries` and `stair_exits` identify each boundary. Ground approach is restricted to the bottom corridor; upper-platform walking now uses its elevated support plane, while arbitrary terrain detection remains outside this implementation.

The earlier continuous-only pass completed all 26 then-existing CTest targets, including 12 transfer interruptions. Minimum whole-shoe clearance was approximately -0.00000072 for the linear CPU routes and -0.00000460 for the dual-quaternion CPU/native routes, within the 0.0002 numerical tolerance. Both native views completed 1,800 GPU skinning comparisons and followed identical physical traces. The analyzer saves `acceptance.json` and `inspection-index.png`; the default output directory is `build/continuous-stairs-final`.

### Free ground movement and entrance recognition

The shared ground spans -9 to +9 on both horizontal axes, surrounding the existing staircase. Free walking uses the original acceleration, steering, start and stop planners; input is a rig-space planar direction, not a forward/back scalar. The renderer transforms camera-relative arrows into this same coordinate system during both ground and stair travel. The isolated manual diagnostic keeps its original Up/Down and Left/Right controls.

A bottom approach requires movement and facing within 25 degrees of +X, body Z within 0.55 of the stair center and an X position before the first riser. Braking begins at X=-0.85. Entry rechecks the requested direction after gathering, and every deformed shoe vertex must fit inside the tread width with a 0.08 margin. A canceled, sideways or out-of-corridor request returns to free walking. The actual contact Z coordinates remain unchanged during transfer and the first stair placements; they are not snapped onto the centerline. Green ground markings show the approach corridor.

Ground movement treats the staircase sides and back as a solid rectangle enlarged for the animated shoes. It predicts braking space, stops requests aimed into a wall, and constrains actual/predicted first-step root travel with a swept rectangle and sliding. A validated bottom approach alone bypasses that boundary. Walking beside the staircase therefore stays on the floor. This is conservative fixed-course collision, not a generic character capsule or arbitrary obstacle solver. The geometry regression checks full shoe triangles independently, including turning away from each wall and diagonal corner approaches.

`FreeStairNavigationTests` covers left/right bypass, both side walls, the back, an off-center approach and a diagonal corner in linear and dual-quaternion skinning, then two valid offset entries. It also checks that a blocked character can walk away. The diagonal case retains the regression for a quintic easing result rounding slightly above 1; normalized easing is bounded before being used as an animation blend weight.

```powershell
ctest --test-dir build -C Release -R FreeStairNavigationTests --output-on-failure
./tools/verify-free-stairs.ps1
python tools/analyze-free-stairs.py
```

The native free-movement route uses ordinary world-direction inputs to visit five points around the staircase, pauses to finish each stop, then faces and enters the bottom corridor. It checks that no bypass segment enters the stairs, that the final gathered placement is on the first tread, and that all 3,300 frames per view pass GPU skinning and Vulkan validation. CSV fields `entry_available`, `ground_blocked` and `navigation_waypoint` distinguish entrance eligibility, wall blocking and the automated inspection route. Waypoints belong only to this diagnostic; interactive movement has no route follower.

The earlier ground-only free-navigation pass completed all 27 then-existing CTest targets, including the 14 obstacle/bypass cases and two offset entries. Side and rear-oblique native runs each passed 2,700 GPU skinning comparisons with no Vulkan validation errors; their physical traces matched exactly and neither entered during bypass. The analyzer writes `acceptance.json`, `route.png` and `inspection-index.png` under `build/free-stairs-final`.

### Free upper-platform walking and descending entry

The highest surface runs from `TopStart=2.13` to `TopEnd=5.69`, at height `Count*Rise=0.64`, retaining the 2.4-unit course width. The ground extends to +/-9, and continuous ground travel is bounded to +/-8 so that animated shoes remain on the floor. After both ascending feet reach the top, the controller captures their actual transforms and transfers to authored walking on this elevated plane. No world-position reset or ending clip is used.

The continuous travel state appends Platform (5) and DescentApproach (6) to the existing Ground (0), Approach (1), Entry (2), Steps (3) and Exit (4). Free platform walking uses the existing steering, start and stop planners with body Y and the contact plane both referenced to the 0.64 surface. Root and predicted first-step travel are constrained to an interior rectangle. Every final deformed shoe is then checked against the top rectangle and support height, correcting the ankle only if necessary; mixed calf/foot weights are included. Boundary requests stop walking, while turning requests can change heading within the constrained area.

Moving toward -X while facing the upper opening within 25 degrees and remaining in its center corridor starts DescentApproach near X=3.18. The current step finishes before rechecking the input and complete shoe bounds. Entry captures the current platform feet at level 4 and uses the descending leg planner from those contacts. Canceling or reversing before the first descending placement returns to free platform standing; once a swing is committed, it finishes and gathers on the selected tread. The bottom exit still transfers to ordinary ground walking.

A 30 Hz regression exposed roughly 0.00048 units of penetration in the blended platform-to-stair pose despite valid endpoint poses. Transfers now recheck the actual skinned vertices and triangles after local-pose blending and the ankle solve. The retained 30/60/120 Hz linear route checks now clear at about -0.00000084; the 60 Hz dual-quaternion route clears at about -0.0000083, within the 0.0002 numerical tolerance.

`PlatformLocomotionTests` exercises four platform edge directions in both skinning modes, platform contact height, snapshots, pause, reset and a full descent to ground. Twelve additional release/reverse branches cover the upward handoff, descending approach and descending handoff. Validation was split into baseline tests 1-25, then focused reruns of tests 26-28 after fixing the transfer penetration; all 28 targets passed across those runs. This remains a kinematic controller for the fixed course, not a support-force or arbitrary-terrain solver.

```powershell
ctest --test-dir build -C Release -R 'ContinuousStairTests|FreeStairNavigationTests|PlatformLocomotionTests' -j 3 --output-on-failure
./tools/verify-platform-walk.ps1
python tools/analyze-platform-walk.py
```

The native platform route climbs, walks forward and in both lateral directions on the platform, pauses, approaches the upper opening, descends and continues on the ground. Its CSV adds `platform`, `left/right_surface_clearance`, `left/right_platform_overhang`, `platform_visits` and `platform_descents`. The surface clearance also checks complete triangles during the descending pose transfer. The native harness requires all seven travel stages, platform travel on both sides, no shoe overhang during free platform walking, a final ground stop, Vulkan validation and GPU skinning verification on all 2,700 frames per view.

### Shared-scene handling acceptance

The shared-scene controller now brakes before sharp heading changes and accelerates as the body aligns. Its bounded yaw speed is 2.4 rad/s with 7.2 rad/s² acceleration; first-step prediction and release coasting use the same profile, and snapshots validate the corresponding rate limit. The standalone authored-walking inspector retains its previous steering profile. No GLB keys, skin weights or ending poses are changed.

The former entrance required facing within about 9.94 degrees. With the default 35-degree camera angle, the nearest diagonal keyboard direction differs from the stair axis by 10 degrees and could never satisfy that test. Both stair openings now allow 25 degrees for requested direction and facing, covering the 22.5-degree worst case of eight-way camera-relative input. Position and complete-shoe width checks remain in force. Blocking no longer freezes a needed ground turn, and an already resting character can enter without requiring a new walking step first.

Platform braking prediction now uses the maximum landing/gather travel, `0.2844 * speed + 0.06`, with the existing root and complete-shoe boundary checks. Sustained pressure into an edge must settle without repeatedly restarting the gait; turning away must still work. These checks run in both linear and dual-quaternion skinning.

Identical-input measurements at 60 Hz, starting from cruising walking:

| Request | Old-direction travel before / after | Time to within 15° of heading before / after |
| --- | --- | --- |
| 90° turn | 1.360 / 0.295 model units | 1.267 / 0.717 s |
| 180° reversal | 1.314 / 0.249 model units | 2.567 / 1.383 s |

The 10° and +/-22.5° entrance probes previously failed to enter during their five-second observation windows. They now reach the transfer state in about 1.83-1.87 seconds from the defined nearby spawn; the blocked 60° facing probe reaches it in about 1.27 seconds. These measure entrance recognition and handoff initiation, not completion of the first ascending foot placement. Release travel remains below 0.5 model units in the turn probes. In the sustained platform-edge probes, the last second has zero ankle travel and zero gait restarts; reversal then moves the body about 1.47 units away within 2.5 seconds.

```powershell
ctest --test-dir build -C Release -R LocomotionHandlingTests --output-on-failure
./tools/verify-locomotion-handling.ps1
python tools/analyze-locomotion-handling.py
```

`LocomotionHandlingTests` retains the failed direction/entrance cases as regression checks, plus the two edge-pressure skinning cases. The native turn review captures the initial pivot densely, repeated 90° turns and released stops for 1,080 frames. A separate 2,700-frame platform route checks traversal, edge support and return to ground. The recorded pass completed all 29 CTest targets and all 3,780 GPU skinning comparisons, with Vulkan validation clean. `comparison.png`, `inspection-index.png` and `acceptance.json` are saved under `build/handling-final`. The controller still completes committed placements and retains the deliberate entrance braking/gather sequence; these measurements do not certify whole-motion naturalness.

### Isolated top-landing turns and forward descent

The isolated manual controller retains planted-foot turns. The shared upper platform now extends 3.0 model units beyond the four regular tread runs, ending at X=5.69. Mesh construction and height queries share `TopEnd`. Turning first brings both feet deeper onto that landing. Each 45-degree sector consists of two 0.38-second placements: the swing shoe lifts and moves to a rotated footprint while the other shoe keeps its world position and orientation. Body heading advances by half a sector per placement. Heading, both shoe headings, pending placements and the platform approach are included in snapshots.

Hold Left or Right to reach the opposite heading. Releasing finishes the committed two-foot sector, leaving both shoes and the body aligned. A partially completed turn can be resumed in either direction. Forward/backward travel is blocked at intermediate headings; turning is restricted to the top landing. Once facing downstairs, Up first brings the feet back toward the stair corridor and then descends with knee poles facing the new heading. Full rotated shoe bounds are fitted inside the chosen tread before committing a placement.

`ManualStairTests` additionally covers both turn directions at 30/60/120 Hz, support-foot stability, partial-turn release/resume, blocked travel at intermediate headings, forward descent, and snapshot continuation during turning. Run `tools/record-manual-stairs.ps1 -Turn -OutputDirectory build/stair-turn-review` for the complete native ascent/turn/forward-descent review and trace checks. No mid-stair turning or free movement around the landing is provided.

### Descent contact timing and arm coordination

The first forward-descent implementation kept the swing shoe above the higher tread until 65% of a step and lowered it near the end. Its nonpenetration/reach checks missed the long airborne interval. Descent now plans each lowering interval from the moment the **complete rotated shoe** clears a riser. Clearance lift is at most 0.025 model units above the starting tread, each riser drop uses a smooth 0.18-phase interval, and the shoe is down by 80% of the placement. Body lowering follows the reaching/landing portion, leaving a final contact/transfer interval instead of hovering until the last instant.

The manual arm pose previously used an independent clock. Platform approach and turning changed that clock without preserving correspondence to the selected swing leg. Manual stair arms now sample the authored clip from actual left/right leg separation in the body's facing coordinates. First placements and closing placements sample only their corresponding part of the cycle; backward travel follows the same geometric relationship. Turn/platform placements use reduced arm amplitude. Bone-chain ancestry resolves this asset's swapped hand suffixes.

Diagnostics distinguish sampled nonpenetration from actual support: planted-shoe gap to the selected tread and coverage of the low sole samples are measured separately. The reference shoe sole is curved, so full low-sample coverage is not assumed. Regression checks require gap below 0.005, coverage at least 0.18 for the complete shoe, landing by phase 0.8, limited swing height, and opposite arm/leg lead in at least 98% of dominant-separation descent samples. The focused 60 Hz case improved from 26/166 opposite-lead samples to 161/161. Snapshot continuation is also checked during the descending swing. These remain kinematic/geometry checks; the native review is still needed to assess appearance.

For the manual stair review, `--review-skinning-only` enables GPU vertex/reference comparisons without the full-frame depth/AO verification suite. For example, add it to `--workbench-stairs-review --review-stair-turn --frames 930`. The 930-frame descent check covers 9,004 skinned vertices each frame. The existing `--verify-skinning` diagnostic retains its broader prepass verification behavior.

### Complete shoe mesh and riser collision correction

The former contact sample set required at least 0.999 total weight under a foot bone. In `final.glb`, that retained only 246 of the 700 shoe vertices and excluded 454 vertices with mixed ankle/calf weights. An independent check of the entire rendered shoe reproduced penetration of about 0.155 model units even while the old contact probes passed.

Manual stair control now uses all vertices of the named shoes/boots mesh, assigned to a leg by skin-chain ancestry. Neutral footprint planning checks this complete envelope, and the tread run is 0.56 instead of 0.42 to fit the roughly 0.467-unit shoes. After each IK solve, the actual deformed shoe is checked again. A shoe edge encountering a higher riser's wall retreats along the tread; it does not lift the entire planted sole above its selected tread. Vertical correction is used for remaining surface penetration. The source asset, skin weights and animation keys are unchanged. The legacy scripted ascent reference retains its original rigid contact calibration; this correction targets manual stair control.

The independent manual regression transforms all shoe vertices and clips every shoe triangle against the stair prisms. It runs with both linear and dual-quaternion skinning and checks descending-swing snapshot continuation. Complete-shoe clearance improved from roughly -0.155 to floating-point noise, while planted-sole gap remains below 0.005. Coverage uses the full low-sole population: the curved source sole has a baseline near 0.218, so its threshold is 0.18, rather than the former rigid-subset threshold of 0.45. This accompanies the stronger whole-triangle penetration check, not a replacement for it. Native capture can also verify every skinned vertex with `tools/record-manual-stairs.ps1 -Turn -VerifySkinning`.

`ManualStairTests` checks no-input and paused behavior, short presses, stopping on the first tread, top/floor bounds, both directions, mid-swing reversal, invalid snapshots, deterministic continuation, selected tread height, clearance and reach at 30/60/120 Hz. `tools/record-manual-stairs.ps1` records an input-driven ascent/top stop/backward descent/floor stop, checks Vulkan validation and verifies all 600 trace frames. Review CSVs append manual mode, left/right tread levels, active swing, direction, completed placements and measured stair clearance/IK errors. These are geometry and kinematic checks, not proof of human motion quality.

### Interruption and multi-view acceptance

The interruption matrix branches from both turn placements and from either descending foot at lift, edge-crossing and landing phases. Each snapshot is tested with release and with a short reversal followed by release: 16 cases in total. It checks complete shoe triangles, per-frame foot/body displacement, completed gathering and a stable settled pose. A reversal at the middle descending checkpoint exposed a roughly 0.0031-unit riser intersection between valid vertices. The runtime correction now clips actual deformed shoe triangles against tread prisms as well as checking vertices. The independent regression retains its own clipping implementation.

Manual stair reference legs now use the existing grounded `walking` start pose rather than the wider Idle stance. This changes the neutral leg reference without editing animation keys or using the authored ending poses `walkingEntry` / `walkingIdle`. Scripted replay keeps its previous reference.

Run the following from the repository root after building Release:

```powershell
./tools/verify-stair-acceptance.ps1 -OutputDirectory build/stair-acceptance-final
python tools/analyze-stair-acceptance.py build/stair-acceptance-final
```

The native route includes ascent, a released/resumed turn, forward descent, release/gather, reversal and final descent to the floor. It runs 1,200 frames each from side, front and rear-oblique cameras, saving 16 keyframes per view. The side run additionally verifies GPU skinning every frame. The harness checks Vulkan validation, complete traces, shoe clearance, IK reach and the final gathered floor state. The analyzer checks that camera selection does not change the physical route and writes `acceptance.json` plus `inspection-index.png`.

The recorded pass completed all 16 CPU cases and all three native views. Minimum triangle clearance was approximately -0.00000060 in the CPU interruption matrix and -0.00000728 in the native route, within the 0.0002 numerical tolerance. All 1,200 side-view frames passed GPU skinning verification. The selected views support inspection of contact, stance, arm coordination and garment appearance; they do not certify natural human balance or all garment self-intersections. The skirt remains skeletal animation rather than cloth simulation.
