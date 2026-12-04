# Current character asset

The workbench uses `assets/models/character/final.glb`. Animated mirrors starts with `walking`; Rough reflections retains the `Hello` pose at 0.50 seconds for its comparisons. The leg-IK and rough-reflection launch scripts also load the new asset. The original `character.glb` remains available for historical benchmark and test fixtures.

## Import checks

- glTF 2.0 with embedded buffers and textures; no external resources required.

- 149 nodes, one skin with 132 joints, 17 primitives and 8,920 vertices.

- Joint names and ordering match the original character.

- 26 animation clips, including 13 zero-duration object Action clips. These static clips are retained as exported and can clutter the animation selector.

- Authored clips include `walking` (1.875 seconds), `walkingEntry` and `walkingIdle` (both approximately 2.083 seconds). The old `Guide` clip is absent.

## Walking behavior

`walking` is an in-place animation: the root has no horizontal displacement. It can provide the base pose for controller-driven locomotion. The Character locomotion showcase now blends Idle and walking and advances walk phase from actual movement distance. Its separate procedural mode retains the existing foot planning and IK setup; the workbench opens authored mode with procedural gait adaptation disabled. Original full clip provides a native-speed, full-clip reference; Experimental gait adaptation opts into the separate generated behavior.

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

The default reference offset remains zero. The low-level controller leaves labels off until enabled; the workbench contact preset enables its timing labels. Initial timing windows are editable hypotheses from foot travel, not ground-contact detection. The inspector can test a lower-envelope reference, and calibration by itself does not reposition geometry. Explicitly enabling authored foot locking uses this reference for IK targets. Raw phase/height samples are archived in [walking-shoe-samples.csv](animation/walking-shoe-samples.csv).

Snapshot review also checks that rejecting an invalid authored state leaves the existing gait mode and pose unchanged; clip lookup and state validation now finish before applying restored state.

## Paired route contact audit

The route audit exports the same 780 frames at 60 Hz with IK on and off. `AuthoredWalkingTests` accepts an optional fourth output argument for this paired CSV (after asset, foot tracks and shoe tracks). `tools/verify-authored-walk.ps1` produces `route-contact.csv` and `route-contact-report.json` automatically.

Before the sole-envelope correction, with the draft windows and zero ground offset, fully weighted, reachable anchors have maximum errors of about 0.0000140 left and 0.0000148 right model units. However, the lowest sampled shoe vertices still penetrate the reference plane by up to 0.013658 left and 0.017993 right during those frames. Locking preserves authored shoe orientation and toe motion: holding one selected vertex does not constrain the entire sole.

Across the route, maximum penetration is about 0.049440 left and 0.045380 right, with the same maxima in the uncorrected baseline. These maxima occur outside full locking; they must not be reported as anchor solver errors. The workbench now displays signed sole clearance separately from anchor error. Negative clearance identifies shoe geometry below the reference plane.

The replay checks stop/turn release and reaches settled Idle, but this does not certify natural motion. At that audit stage, authored foot locking remained off by default. A production preset still needs a sole contact model or authored roll/contact calibration; lowering the reference plane alone would hide penetration by making other phases float. The source loop velocity mismatch also remains unresolved. No animation asset or default contact windows were changed by this audit.

## Sole-envelope constraint

The optional authored lock now keeps the selected vertex anchored in X/Z while allowing its target Y to rise by the difference between that vertex and the current lowest sampled shoe vertex. This preserves authored foot orientation and toe motion. At full weight the source shoe envelope is placed on the reference plane; fading weight blends toward this target, so swing/release frames are not guaranteed nonpenetrating. This is a flat-plane constraint over sampled foot-subtree geometry, not collision detection.

The same 60 Hz paired replay reduces full-weight reachable maximum sole penetration from 0.013658 / 0.017993 to approximately 0.0000003 / 0.0000323 model units (left/right). Contact-target error remains below 0.000015. The residual includes skinning deformation and solver tolerance. Route-wide maxima remain unchanged because they occur outside full locking. Turn releases remain one, stop releases two, and no reach clamps occur. The tests enforce sole clearance within 0.0005 on reachable full-weight samples at 30, 60 and 120 Hz.

`target_error` in the CSV and the workbench Error rows now measure distance to this vertically adjusted target, not to the original fixed-height anchor. Sole lift is displayed separately. Horizontal capture remains fixed throughout support. The GLB, support windows, reference plane were unchanged at that stage; the workbench default is revised by the continuous-motion review below. Timing calibration and source-loop velocity continuity remain open work.

## Release and swing plane protection

The source minimum-height audit found penetration during Stop, turning, Settle and phases outside the draft support windows. Expanding support timing would prolong horizontal locking without fixing that source motion. The draft windows are therefore retained rather than presented as calibrated contacts.

When optional authored foot locking is enabled, vertical plane protection now runs independently of anchor weight: predict the shoe minimum after the blended ankle translation and add only the missing upward translation. At zero lock weight, the source ankle X/Z and foot basis remain free; both legs still use the existing two-bone solver. The guard is derived from the current pose, so snapshot restoration and paused updates require no extra temporal state. Preview and IK-off retain the original motion. Unreachable targets may still clamp; this is not terrain collision or a guarantee for arbitrary assets/settings.

At 60 Hz the paired route maximum penetration falls from 0.049440 / 0.045380 to approximately 0.0000131 / 0.0000323 model units. Full reachable anchor precision remains below 0.000015; turn/stop release counts remain 1/2 with zero clamps. Maximum knee rotation per frame increases from about 5.37 to 7.20 degrees, while maximum ankle displacement changes from 0.1081 to 0.1070 model units. This is a penetration improvement, not proof of smoother motion. The geometric floor clamp is position-continuous but does not guarantee velocity continuity at first contact; visual polish and source timing remain open.

Route tests cover whole-route sole clearance at 30/60/120 Hz and verify that zero-weight plane protection does not pin horizontal swing motion. The feature remains opt-in, with the original support windows, ground reference and animation asset unchanged.

## Contact smoothing

The original plane guard produced its largest 60 Hz knee rotation at frame 364 (Reverse): about 7.20 degrees, while the source knee changed only about 1.16 degrees. The vertical lift barely changed across that frame. Smoothing vertical lift alone did not remove that peak.

Surplus vertical protection now relaxes with a 60 ms exponential time constant; upward corrections still satisfy the plane immediately. The IK bend direction follows the authored pole through a 45 ms filter. Its influence fades with ankle correction magnitude (quintic ramp over 0.04 model units), returning to the source pole as correction vanishes. This avoids retaining a lagged bend on an otherwise unmodified leg. Foot orientation and ankle target remain constrained as before. Filter state lives in the locomotion snapshot and is validated on restore; pause does not advance it.

On the same paired replay, maximum knee rotation decreases from 7.20 to 6.47 degrees/frame and maximum knee displacement from 0.09755 to 0.07244 model units/frame. Route maximum sole penetration remains approximately 0.0000134 left / 0.0000324 right; contact-target error is below 0.000015. Turn/stop releases remain 1/2 with no reach clamps, and the route settles by its existing end. These are fixed-route measurements, not a universal velocity bound. Tests enforce the 60 Hz reference envelope, 30/60/120 Hz clearance, zero-dt stability and continued evaluation after snapshot restoration. First contact still applies an immediate upward correction when necessary; source-loop velocity mismatch remains separate work.

## Source stride and travel calibration

Normal authored movement previously capped body speed at 0.35 while advancing phase from travel / 1.25, unintentionally producing approximately 0.28x source playback. The selected cycle now estimates cruise speed from each foot's maximum-to-minimum backward stroke projected along the imported forward direction, divided by its cyclic stroke duration. Averaging the two feet gives approximately 1.325 model units/s and 1.932 units per full source cycle (about 0.966 per footfall). This is an in-place-clip kinematic estimate, not automatic contact detection; unequal leg strokes and nonlinear source motion can still slide.

Normal authored cruise uses that fitted speed. Phase continues to integrate actual traveled distance / fitted speed, so a complete cycle covers its fitted travel and full input runs at native source cadence. Movement pace scales both body travel and phase, preserving cycle distance. Source-facing alignment follows movement direction. A one-unit ground grid and a wider unobstructed locomotion stage make travel visible instead of immediately hitting the old +/-2 boundary. Manual movement is bounded at +/-6 within the larger stage.

CPU tests warm up to steady speed and verify cycle travel, returned phase and native cadence at 30/60/120 Hz. Normal replay uses native cruise; the old 0.35-speed route remains only as an explicitly selected regression fixture for earlier IK measurements. Procedural gait behavior is unchanged.

## Continuous-motion review and current workbench default

`tools/record-motion-review.ps1` exports fixed-world-side-view MP4s at 60 simulation frames/s: six seconds of source walking/stop, the complete stair ascent, and an identical-input grounded walking comparison. It retains PNGs and per-frame CSVs. Review capture pins its camera, native pace and playback state, and rejects a changed scene/contact configuration or early closure. Its title explicitly identifies simulated recording cadence; HUD render FPS during readback is not video playback speed.

The first paired trace covered 5.204 model units with identical controller-root travel; the contact solver can still adjust pelvis height. Source-only playback reached approximately 0.0480 model units of shoe penetration; grounded playback reduced that to approximately 0.000033. Fully weighted contact-target error remained below 0.000065 in that trace. These are positional checks, not gait naturalness scores. Lowest-shoe-vertex movement is not by itself a no-slip measurement because the minimum can switch between vertices during roll.

An earlier iteration opened the Character locomotion workbench with the contact preset enabled to address source-ground intersection. This has been superseded by the authored-first baseline below; adaptation is now optional and off by default. Source-only comparison explicitly disables it. Loop preview still bypasses corrections. Low-level controller defaults and original GLB keyframes are unchanged. That review exposed direct Stop-to-Idle foot repositioning. The phase-aware stopping implementation below replaces that transition in normal grounded locomotion; whole-motion naturalness still needs visual review.

## Near-straight left-knee correction

A source/grounded probe found a small reverse sagittal bend in the authored left leg near extension (about -0.021 model units in the sampled trace). Using that almost-collinear source knee as the IK pole amplified the reverse branch to about -0.257. The right leg did not show this branch error.

Grounded walking now projects a movement-aligned anterior hinge into the hip/ankle plane. A clearly flexed, forward source bend remains the preferred direction; near-straight or reverse source bends fall back to the anterior hinge. Filtered poles stay in the forward hemisphere, and a reverse source knee is corrected even if the contact/height adjustment is zero. This preserves the ankle target and authored foot orientation while avoiding the reverse solution. Raw source/loop preview remains available without altering the GLB.

30/60/120 Hz regressions check both grounded knees against the forward target-axis plane. The optional `AuthoredWalkingTests final.glb --phase-probe output.csv` mode exports source arm/leg profiles and raw/grounded knee traces for diagnosis. Hand side must be inferred from upper-arm ancestry rather than the swapped Hand.L/R names.


## Phase-aware grounded stopping

Normal grounded locomotion now finishes the current footfall, gathers the trailing foot, then blends the upper body into Idle. On input release, the controller captures the actual corrected feet and shoe-local hierarchy. The next support-window entrance selects the finishing foot and a bounded 0.22–0.50 second landing interval. Root speed follows a quintic deceleration with an analytically integrated stopping distance. The other foot remains fixed through that landing; after it, the trailing foot takes a 0.36 second gathering step. Both feet stay planted during the final 0.25 second Idle blend and subsequent standing.

Each swing uses a lifted trajectory and interpolates the captured shoe orientation/toe locals toward the Idle shoe. A forward knee pole and reach-aware pelvis correction solve the legs. Reapplying movement during any stage blends the actual feet back to walking over 0.45 seconds. The plan, captured foot transforms and shoe locals are in the CPU snapshot; pause and renderer rebuild do not recapture them.

This applies to grounded manual movement and the natural-pace route. Source-only preview retains direct animation blending. The legacy slow paired diagnostic route (`StartRoute(..., false)`) keeps its original movement/release behavior so its historical measurements remain reproducible. Normal grounded stopping intentionally changes braking distance relative to source-only playback; requested walking travel before release remains identical. The support windows are still an editable preset, and this is a bounded flat-ground controller, not contact detection or a general motion-matching system.

`AuthoredWalkingTests` checks four release timings at 30/60/120 Hz, both swing sides, planted-ankle drift, sole clearance, reachable targets, pause/snapshot continuation and standing history. Additional cases resume input during landing, gathering and settling after turning. Run `AuthoredWalkingTests.exe assets/models/character/final.glb --stop-probe build/stop-probe.csv` for measured ankle trajectories. `tools/record-stop-review.ps1` records normal-speed fixed-side videos at two release phases and checks complete landing/gather/settle/standing traces and floor clearance. Positional checks do not certify the artistic quality of the full gait.


## Grounded first-step transition

Grounded manual control and the natural-pace route now start from the feet currently on screen. The foot trailing along the requested direction goes first; a nearly balanced stance uses the saved next-foot choice. The other shoe, including its toe locals, remains fixed in world space through the first step. Normal bounded acceleration continues while the first shoe follows a lifted trajectory toward a predicted placement, using the same steering, speed and boundary rules as movement. A full-input step lasts 0.5 seconds; lower input magnitudes lengthen it up to 1 second.

The landing pose is sampled just inside the selected foot's support window. After landing, a 0.25 second handoff blends the feet back to the authored cycle. Clip-phase velocity ramps smoothly from the first-step endpoint into normal distance-driven playback; phase therefore has a deliberate entry offset rather than always equaling total travel/reference speed from reset. Incoming ground-contact anchors survive the end of the handoff. The knee pole begins at the captured current bend direction and transitions over 0.2 seconds, avoiding an instantaneous reverse-to-forward branch change at an almost straight Idle leg. Reach margin is introduced gradually as well.

A release during the first step captures the current corrected pose and keeps that same swing foot for the stop planner's finishing landing. Reapplying movement during an unfinished stop retains the existing resume transition; starting after a completed stop uses a fresh first step. Nonzero steering changes during the committed first placement take effect after touchdown. This is a flat-ground preset controller: it does not add turn-in-place clips, motion matching, terrain contact sensing or a general balance solver. The original GLB and source-only animation preview are unchanged.

The entire first-step plan, captured foot/toe transforms, initial knee directions and handoff phase are included in CPU snapshots. Changes to loop/contact/skinning mode clear incompatible plans. The workbench displays First step / Entering walking cycle / stop stages, and hides the source support-window overlay while a generated placement owns the feet.

`AuthoredWalkingTests.exe assets/models/character/final.glb --start-probe build/start-probe.csv` checks both first-foot choices and forward/turned starts at 30/60/120 Hz, fixed support, ankle and knee continuity, floor clearance, reach, pause/snapshot continuation, and repeated short taps followed by a different direction. `tools/record-start-review.ps1` exports a 7.2 second, 60 fps fixed-camera sequence: short tap and settle, full first step and stop, then a turned restart and stop. `tools/analyze-start-review.py` verifies the stage sequence and sole clearance. Pose and velocity limits are regression envelopes for this preset, not human biomechanics scores; final motion quality still requires watching the complete sequence.


## Compatible grounded standing stance

A visual follow-up found that source Idle places the ankles about 0.67 model units apart, while walking uses about 0.34. Blending those legs and returning to Idle after every stop made each start/stop narrow and widen the stance, including a substantial change in knee bend direction. Fixed ankle targets alone did not address that pose mismatch.

For the current final.glb grounded locomotion preset, standing now uses the leg-local hierarchy from the two-foot standing pose at walking time zero, composed under the original Idle pelvis/torso. The authored Idle expression and upper body are retained. The same leg basis is used when blending into the walking loop and when planning the stopped foot goals and toe locals. Raw Idle, source-only comparisons, loop preview and the GLB remain unchanged. This is an asset-specific standing-pose adaptation, not a generic inference that every clip's first frame is a valid stand.

The source clip audit also found that walkingEntry starts at a walking-stride pose and ends in a stopped pose; walkingIdle holds the latter pose, with one foot raised relative to the standing reference. Their names alone therefore do not justify using them as start-to-walk transitions.

Regression checks require grounded standing and completed stops to retain the walking-compatible stance width, alongside the existing planted-foot, knee/ankle continuity, clearance, snapshot and short-tap checks. Re-recording `tools/record-start-review.ps1` provides the same normal-speed input sequence for comparison. Matching stance removes an identified pose discontinuity; it does not by itself certify natural weight transfer, foot roll or the whole authored walk.


## Stop and turn continuity

Normal grounded steering stores angular velocity in the CPU state. Requested heading is approached at up to 1.2 rad/s with angular acceleration bounded to 3.6 rad/s², instead of instantly entering and leaving a constant turn rate. The first-step placement prediction uses the same steering integration. A release during a turn captures the current heading and angular velocity, then brakes rotation to zero; final standing foot goals use that final heading. Snapshots retain the turn continuation. The legacy slow paired replay keeps its original heading rules for historical regression comparisons.

Stopping now retains 8% of the release speed at the end of the first landing and eases that remainder to zero during the gathering step. Both speed segments use quintic easing with exact integrated travel, so the root no longer freezes while the final foot is still moving. A small 0.035-unit lateral pelvis offset passes toward each support foot during the corresponding placement, while independent world-space shoe targets remain fixed. This is a pose-level support-transfer approximation, not a mass or balance simulation.

CPU checks bound angular-rate changes at 30/60/120 Hz, release midway through a turn, restore the angular state during stopping, and require stable standing afterward. Existing stop checks also require forward travel during gathering and fixed support feet. Run `tools/record-start-review.ps1 -Mode Turn -OutputDirectory build/stop-turn-review` for a normal-speed sequence of walking into a turn, releasing halfway through, then starting back in the other direction and stopping. The CSV includes yaw and angular velocity; its analyzer checks rate continuity and both settled stops.


## Authored-first baseline (current default)

Character locomotion now opens with gait adaptation **off** and standard glTF linear skinning. Original full clip resets the actor and plays the entire walking clip at native 1x timing, including the original first 0.4167 seconds. It does not mix Idle into the clip, replace leg locals, solve knees, lock feet, plan start/stop steps or add pelvis/turn corrections. It holds the authored endpoint rather than looping across the known mismatched full-clip seam. The source timeline can be scrubbed, paused and restarted, and its mode/time survive CPU snapshots and renderer rebuilds. Selecting this reference also selects linear skinning; the UI exposes dual-quaternion skinning as an explicit geometry-deformation comparison.

Control locomotion restores the pose-matched 0.4167–1.875 second interval and uses the fitted stride for world travel. All local joint animation remains the original Idle/walk blend, including pelvis, knees, arms and toes. Starting/stopping still blends those authored poses; this is distinct from the exact full-clip reference. Source floor penetration remains visible instead of silently changing the keys to hide it.

Experimental gait adaptation is the opt-in boundary for the previous generated first steps, foot locking, knee solves, standing-leg replacement, pelvis shifts, phase-aware stops and smoothed turning. The checkbox says that it changes these poses. The separate procedural gait and stair showcase remain available. Replay authored / Replay adapted resets the same trimmed loop and input route so a comparison cannot accidentally inherit the full-clip preview range.

`AuthoredWalkingTests --fidelity-probe` compares every original-preview bone transform and morph weight to direct GLB clip sampling at 30/60/120 Hz, checks native timing and endpoint hold, restores a snapshot and verifies that movement mode preserves the original blended joint-local transforms and distance/stride phase. `tools/record-authored-baseline.ps1` records original-clip.mp4 (2.5 seconds including endpoint hold) and authored-movement.mp4 (6 seconds with movement/stop), with Vulkan validation, GPU skinning verification for the original clip, and a trace report. A source preview is an animation-fidelity reference; the experimental gait remains a separate adaptation experiment.


## GLB-only visual acceptance audit

The Blender source project is unavailable, so this audit uses the exported final.glb as its reference. It does not claim comparison with the pre-export Blender scene. Run `build/Release/AuthoredWalkingTests.exe assets/models/character/final.glb --acceptance-probe build/authored-baseline/acceptance.csv`, then `python tools/audit-authored-baseline.py build/authored-baseline` after recording the baseline videos. The tool writes an exact-time numerical report, a transition plot and a pelvis-aligned image comparison. Image pairs use the nearest captured 60 Hz original frame (about 4–6 ms offset here); numerical pose comparisons sample the exact animation time.

The CPU fixture matches the recorded moving actor's root, speed, blend and clip time. Maximum joint-local matrix error against the expected authored Idle/walk blend is about 0.000002. During the 1–4 second cruise interval, maximum leg-joint deviation from pure walking at the same clip time is about 0.0012 degrees. This supports authored-pose preservation during cruise, not Blender-project equivalence.

At 4.3833 seconds, actor travel and clip time stop, but walking blend weight is still about 0.905. It continues blending toward Idle until 5.9167 seconds. Over that stationary interval the ankle joints move approximately 0.514 left / 0.425 right model units, and final leg-joint deviation from the frozen walking pose reaches about 28.6 degrees. This isolates the remaining visual change to the Idle transition rather than hidden IK or foot planning. These are ankle-joint displacements, not measurements of sole slip.

Within the draft support windows, backward sole-proxy speed medians are about 1.085 left / 1.508 right model units/s, versus the 1.325 reference speed. These proxies do not establish actual contact or prove slipping; they show why one fitted cruise speed is a compromise. The native cruise playback-rate check still passes.

The author identifies walkingEntry and walkingIdle as ending poses. They are retained for presentation use and are excluded from interactive locomotion; matching endpoint poses do not establish that a clip is intended as a locomotion transition.



## Interactive locomotion scope

The character workflow is interactive locomotion: authored walking provides the motion base, while input drives travel, speed and heading. Existing procedural foot/contact/start-stop adaptation remains available as a separate comparison. Original full clip is a source-animation reference.

walkingEntry and walkingIdle are the author's ending poses, not interactive stopping clips. The attempted automatic ending chain, its controller state, UI option, review flag and dedicated implementation/tests have been removed. These animations remain untouched in final.glb for their original presentation use. Interactive movement does not wait for an ending-clip exit phase and does not enter either ending pose. Future procedural stopping must be driven by movement state, gait phase and support contacts while preserving the authored walking base.
