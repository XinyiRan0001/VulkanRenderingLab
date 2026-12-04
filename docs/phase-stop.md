# Authored-step procedural stopping

The Character Lab's **Control locomotion** mode enables **Finish authored step on release**. It uses the `walking` cycle as the pose source. The artist's ending clips are excluded from locomotion.

On release during established walking, the controller searches the early overlap of the draft left/right support windows for a low-sole authored landing pose. Root travel and animation phase share the same integrated deceleration curve. After landing, the upper body blends to Idle over 0.25 seconds while the legs retain the authored landing stance. This avoids pulling planted legs into the wider generic Idle pose. Short taps retain the existing Idle/walk blend.

Contact IK is additive and bounded relative to the current authored/blended pose: by default each ankle can move at most 0.08 model units and each hip/knee can rotate at most 12 degrees. Final FK results are checked after interpolation; corrections are reduced or discarded when they exceed the budget. Authored foot orientation is preserved. The panel exposes both budgets and remaining contact error. These limits deliberately permit residual foot slip or penetration rather than forcing a different leg pose. Draft support windows are estimates, not ground-truth contacts.

Movement input interrupts a stop using a 0.22-second blend from the visible pose. Releasing again during that blend brakes into the stored ready stance. Snapshots preserve the plan and captured contact vertices. Original full-clip preview bypasses the feature; the older full experimental gait planner is a separate mutually exclusive mode.

## Procedural gather step

**Gather feet after landing** is enabled by default. After the authored landing and torso settling, the controller transfers its body toward the newly landed support foot over 0.18 seconds. It then moves the trailing foot on a smooth raised arc into a neutral footprint derived from the walking clip's initial standing leg configuration. The footprint is translated around the actual support foot; it is not an ending animation. A final 0.18-second balance stage precedes standing. The foot stays in place when the planned travel is below 0.10 model units, and plans longer than 0.9 leg lengths are declined rather than forcing an extreme reach.

The support contact tracks one captured shoe vertex while the foot flattens. The body shifts toward the resulting stance, both legs use two-bone IK with continuous knee poles, and the controller checks target reach and shoe clearance. This is a kinematic approximation of weight transfer, not a physics-based center-of-mass or balance simulation. Support errors and unreachable targets remain visible in diagnostics. New movement input interrupts any stage from the visible pose.

The existing 0.08-unit / 12-degree budgets still apply to **contact correction during the authored landing**. They do not cap the intentional travel of the generated gather step: that step creates new leg targets. The panel and CSV therefore report planned foot travel, target placement error, sole clearance and final fore-aft stance gap separately. Disable gathering to compare against the previous landing-only behavior; changing the checkbox resets the character.

Validation: `PhaseStopTests` covers releases on both landing sides at 30/60/120 Hz, correction budgets, deterministic snapshot continuation, stable standing, resume/turn/release and short taps. `tools/record-phase-stop.ps1` records two 60 fps native reviews with Vulkan synchronization validation. The review CSV appends `phase_stop`, `landing_side`, per-foot actual ankle/joint correction, remaining contact error and budget limitation flags. Foot XYZ columns remain lowest shoe vertices and must not be interpreted as fixed-vertex slip measurements.

This is a bounded stop controller, not a complete locomotion solution: directional walk clips, authored start/stop clips, exact contact labels and terrain-aware step planning remain separate work.
