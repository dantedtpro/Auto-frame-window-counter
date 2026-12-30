# Auto Frame Window Counter v1.40.0

Practice and analysis only. Do not use it for records.

1. Play a level (no practice mode), or pause > logo button > Macros and pick a file.
2. Press Analyze. When it ends, the replay shows every frame window.
3. Every option has a "!" (menu) or info button (Geode settings) that explains it.

Editor: analyze the level in play mode, open it in the editor, pause and tap "Windows: On". After an edit settles, the analyzer picks inputs near the old and new object positions. It uses recorded height and time when available. Automatic checks leave the macro unchanged. Manual Update windows can repair a failed input if Repair is selected.

Quick check (Home): analyzes and replays without saving anything or leaving windows in the level.

Macro formats: .gdr2, .gdr, .gdr.json, .mhr.json, TASBot and Echo .json, .zbf, .kd, ReplayBot v2 (frames), xBot (frames).
Video needs ffmpeg.exe in the mod config folder or in PATH.

## Smart Nerf (experimental)

1. Analyze a complete run from the beginning. Open the matching editor layout, stop playtesting, pause and open the mod.
2. In **Clicks**, choose **Nerf** on the desired press. Set 2–16 consecutive ticks at 240 TPS and select **Find change**. Close the panel to cancel.
3. Compare the gray and green collision bounds and review the measured windows. **Apply** commits the proposal as one transform in editor Undo. Reanalyze after editing or undoing.

The original playtest tracks nearby objects along both players' paths from 24 ticks before the press through 180 ticks after it, extending through long holds. Native playtests handle portals, dash orbs, pads, mode changes, moving groups and triggers. Their effects depend on GD editor playback. Trigger controllers are left unchanged. Locked, ambiguous or non-interactive instances are skipped individually. A complete run and a reproducible editor snapshot are required.

The search tries integer moves of 1–8 units per axis, including translating rows of up to three objects and separating opposing gap boundaries. Eligible hazards can shrink by 5–20% in 5% steps. Cost uses total travel across edited objects and a 30-unit equivalent for scaling. The minimum applies to this discrete candidate set. Measurements stop at the first failure or 16 ticks per side. The original press must be inside the window. Neighboring presses keep both original margins per player and control. Alternate offsets must reach the recorded exit area.

Every trial restarts from zero. Both players must follow the original route outside the local section. The proposal is serialized and loaded in a second detached layer to repeat the route, window, neighbor and skip checks. Skip probes include omission, local silence, both lanes, three hold timings and omission combined with shifted neighbors. A newly successful bypass rejects the edit. A press already skippable by simple omission cannot be targeted. The probes are finite. Arbitrary alternate routes and nondeterministic trigger behavior may escape detection. Test on a duplicate until the native editor and Undo have been verified on Windows.

## Pathfinder

**Options > Analysis speed > Pathfinder Live** is on by default. The level stays visible during the search. Cyan tracks P1, gold tracks P2, and red shows the last failed approach with a cross at the collision position. The live panel shows the attempt, physics tick and last hit. Object numbers are type IDs. The preview samples recent motion and skips teleport jumps. Disable Live to use the regular hide-level preference.

Open a classic level in normal mode and choose **Home > Pathfinder**. A macro is optional. The search runs in test mode from the start, can use the last recording and measured windows, and also tries an empty input sequence. F6 cancels. The progress bar reserves its final 10% for timing checks and verification. Best route shows the furthest level position reached. Search ETA estimates the current phase using cumulative progress and elapsed time. The search estimate requires two improvements from separate failed attempts, six seconds of observation, at least three attempts and a recent gain. Calculating replaces estimates below five seconds and those without enough data. After 12 seconds without a new best, No progress replaces the estimate. Timing and verification have their own estimates. The clock shows total elapsed time. After 24 seconds without progress, the search retries from spawn on the next eligible attempt. After 90 seconds without progress in position, timing checks or verification, it stops with a diagnostic. The search never inserts its snapshots into the Practice checkpoint array. A frozen physics tick triggers a retry from spawn before stopping with an error. After a long fall, the search can retry from the last observed takeoff point. Corrections can rejoin a recorded suffix. Paired jumps and joint timing shifts of two holds provide a fallback when isolated edits fail. On stalls the search also retimes earlier holds, looking back up to twelve preceding presses while preserving later inputs. Ten minutes is a performance target. Search stops on verification, cancellation, exhausted candidates or a safety limit such as 4096 failed attempts without meaningful tick progress. With checkpoints on, single-track searches test settled sections early and reuse checks only if the input history through their horizon matches. Repeated collisions in two-player levels also trigger edits on the other control channel. The game processes level physics, portals, slopes, triggers and modifiers. Shared duals use one track. Two-player classic levels use separate jump tracks with individual timing checks. Platformer movement is unsupported. A solution is not guaranteed.

The search first samples five-tick intervals with taps and holds, then explores individual ticks, paired jumps and earlier corrections. Successful lead times guide later obstacles. It favors fewer inputs and tests nearby timings three ticks to either side of a candidate. Before verification each press and release must independently survive shifts of -2, -1, +1 and +2 ticks through the next 144 ticks or the end. Failure sends the search back to that input regardless of later gains. These are local samples. They cannot establish a global minimum difficulty. Input changes are at least 12 ticks apart and consecutive presses at least 32 ticks apart. The planner rejects prolonged repetitive timing and sustained near-flat ship flight. Levels requiring those maneuvers may have no accepted solution.

When isolated edits fail, the planner samples combinations of press and release times in a 195-tick approach. It also tries longer input sequences from earlier prefixes and keeps recent successful hold patterns as candidates. The checkpoint cache reserves shared approaches. A repeated two-player collision can restore both tracks of a previous attempt. Repeated cadences in an imported guide are adjusted locally for search. The original recording is unchanged.

Max and Deep control window analysis. Pathfinder performs its own fixed timing checks independently of those profiles.

Two successful full runs from the beginning must agree on the finish tick and movement of both active players at each physics command. On success, open **Macros** and select the new **Pathfinder** AFW file in the imported folder. The selected macro is preserved. Cancellation and unsuccessful verification leave no partial route in the list.

## Analysis

**Options > Window search > Search accuracy** cycles through Fast, Normal, Max and Deep. Deep checks every legal offset within the configured search radius, even after three misses or once the window is wider than the display cap. A failed original replay still reports a desync. When measuring a changed preceding click, the next window can be entirely off-centre. A star marks a split window. The width sums surviving samples, while Early and Late describe the connected region around the recorded input.

Selecting Deep sets a 16-tick search limit, quarter-tick refinement for coarse windows up to 4 ticks, release checks in ship, wave, robot and swing, flexible flight and next-click retries. The survival deadline uses the next press on the same control plus 4 ticks, with a 120-tick fallback. Early rejoin starts off. Deep can take considerably longer. Fractional simulation is experimental. A separate band range controls which results are shown.

The in-level menu displays **Deep (custom)** after a preset option changes. Changes persist across runs and reloads. Leaving Deep restores earlier values for settings still at their preset defaults and preserves edited values. Select Deep again to apply the preset again. The frame-perfect threshold and custom bands stay untouched. Earlier partial analyses require a fresh run. Completed reports remain loadable.

A shared dual input displays the same number at each distinct ring and contributes once to the bands. Two independently controlled inputs count separately even if simultaneous. Reanalyze an older macro if it lacks dual positions. To hide the death message, turn off **Options > Gameplay HUD > Death reason**.

Use **Home > Analyze**, then **Replay** or **Frame Gaps**. In the editor, **Update windows** and **Undo repair** take their place.

**Analysis** lists saved runs. **Load** selects the embedded macro and opens its click report. Choose **Fast**, **Normal**, **Max** or **Deep** on any row to reanalyze in either direction. The destination becomes the active profile. Entering Deep applies its limits once. Running Deep again keeps manual changes. In play mode, reanalysis rebuilds Frame Gaps and saves a separate report. Each new map is archived by generation in analysis-maps. Reanalyze older reports if their original map is missing. Completed reports are also backed up under analysis-backups in the config directory. Opening Analysis checks both folders and recovers level summaries with embedded inputs. Quick checks remain temporary. Prior timings and window edges guide checkpoint placement and test order. Old reports do not contain every trial, so the analyzer checks the physics again. To resume, keep the same profile and settings and use Continue on Home.

The analyzer reuses matching input edits within one analysis, sorts only the affected input range, and checks a local checkpoint before reusing a section of a timing pattern. If the physics trace diverges before the edited input, the analyzer retries that branch from an earlier start. Physics still runs on the game thread.

For a synthetic comparison with and without reuse, run `python3 tests/session_test.py` from the repository root with g++ supporting C++23. The test supplies artificial outcomes for 450 clicks and compares the results to expected windows. Its tick counts do not predict wall time in Geometry Dash.

## Replay notes and duals

Each qualifying press can display a note, even if another press has the same pattern. A later note replaces the current one. The analyzer samples previous-click offsets and repeats the centered search twice without outcome reuse when the measured variation is small and uncapped. Three measurements describe observed differences only. They cannot establish randomness.

Run Analyze again to store both players separately in Frame Gaps. Green bands show surviving regions, mint edges and a lighter blue trail distinguish the second player. Both hitboxes have a red outline.

## Reading Clicks

**Options > Click checks > Click, buffer and hold tests** is on by default. Run Analyze again for these results. Each trial changes a temporary copy of the input list.

- **Required** means removing the press and its matching release caused a death during the trial.
- **Skip** means the omission survived with no observed motion change. **Route** means it survived but changed the path. The test normally runs to the next press of the same button by the same player plus the fixed duration, up to the recorded end. It can finish earlier when the path rejoins the reference. Skipping several clicks together may still fail.
- **Keep** means you can replace a timed press by holding the preceding press. The trial removes the intervening release and the next press for the same player and jump button. It keeps the final release. A required click may be replaceable this way even when the jump timing changes.
- **Buffer** means an early press can wait for the action. The fallback test presses 2 to 6 ticks early, keeps the recorded release and checks for a delayed response or reproduction of the original action. It rejects immediate movement changes. These are sampled tests, not a measurement of the entire buffer range.
- **Hold** means shortening the press caused a death. **Length** means it changed the path but survived. The test shortens to one tick, or one configured substep for very short holds. It also tests the last held input if the recording ends before release. A press that is already minimal has no shorter trial.
- **Untested** means no skip result is available, including older analyses and partial editor recalculations.

Practice recordings retain both sides of a checkpoint restore. Opposite edges one tick or less apart across a restore remain in the replay but are excluded from individual window measurements. Ordinary micro-clicks away from that boundary are unchanged.

Normal play never displays replay rings or counters. Editor windows remain independent.

## Optimizing a route

1. Use **Analyze** on the desired macro. Leave **Click, buffer and hold tests** and **Analyze timing patterns** enabled for both types of changes.
2. Choose **Home > Optimize** outside practice mode. F6 cancels. The optimizer checks the analyzed source from the beginning, then tests groups of skips, continuous holds and timing shifts that increased the following window in the measured samples. Failed groups are split. The search tries up to 48 groups.
3. When a change passes, the mod writes **Original** and **Optimized** AFW copies in the save folder under `importar`. The current macro is unchanged. Open **Macros**, load the desired copy and run **Analyze** to measure its actual windows. AFW copies keep fractional input times and bypass the import offset.

Complete runs must finish. A partial recording is checked only up to its recorded endpoint. The search verifies survival of combined changes, not a global optimum or a guaranteed increase in every window. If no group passes, no new macro is saved.

## Micro-clicks

A full analysis checks a short tap or a result of one tick or less by removing its press and release together, even with optional extra-click checks off. When the test survives and the observed movement matches continuously through the test horizon, the tap has no timing window. Its original events stay in the replay. The CSV marks it as skip with an empty window. A real one-tick timing remains measurable. Reanalyze older reports to apply the new check.

## Frame Gaps

Use Analysis to rebuild missing maps from a saved run. The map plays after the matching replay ends or is stopped. Use **Frame Gaps in replay** to disable this transition. Press the replay key again to exit the map.

Green marks areas occupied by surviving trials. Salmon marks areas reached only by trials that died. A 41% red tint covers everything else, including untested areas. Decoration stays visible. Dim map background is off by default and only affects the backdrop. Blue tracks the actual replay. The red outline follows each active player's collision rectangle. Band counts and enabled window sounds remain active, without window rings.

Full play-mode analyses also test extra jump taps for P1 and, in independent two-player levels, P2 in released intervals of at least 16 ticks. Longer intervals include paired taps and longer holds. Holds of at least 72 ticks can also be interrupted briefly. These branches are sampled independently of the original macro and never enter the saved macro, window statistics or notes. The map samples the analyzer's timing variations and survival deadlines. Green does not guarantee a full clear. Reanalyze old levels for salmon and dual coverage. Keep the .gaps file alongside the projection .bin when copying a saved analysis.


For the mock route and native JSON round-trip test run `python3 tests/route_test.py` with nlohmann/json.hpp in the compiler include path. The test adapts matjson calls to nlohmann. It does not run the Geode hooks or GD.

## Upgrading

Completed analyses and macros remain available. Interrupted analyses from earlier versions restart from scratch to avoid mixing old and new checks. Run Analyze again to populate the new Clicks results.


### Replay and partial runs

A native finish confirms 100%. If automatic alignment or repair cannot prevent a death, the analysis shows its limit and keeps the playable prefix. A recording ending without a finish event is labeled separately. Imported runs marked complete get up to 14,400 extra physics ticks to reach the finish.

With automatic Frame Gaps enabled and a matching finished map, ending the replay or stopping it with F7 starts the Frame Gaps card. Music restarts when the card appears and continues during the intro.
