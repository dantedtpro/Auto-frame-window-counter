# Auto Frame Window Counter v1.31.0

Practice and analysis only. Do not use it for records.

1. Play a level (no practice mode), or pause > logo button > Macros and pick a file.
2. Press Analyze. When it ends, the replay shows every frame window.
3. Every option has a "!" (menu) or info button (Geode settings) that explains it.

Editor: analyze the level in play mode, open it in the editor, pause and tap "Windows: On". After an edit settles, the analyzer picks inputs near the old and new object positions. It uses recorded height and time when available. Automatic checks leave the macro unchanged. Manual Update windows can repair a failed input if Repair is selected.

Quick check (Home): analyzes and replays without saving anything or leaving windows in the level.

Macro formats: .gdr2, .gdr, .gdr.json, .mhr.json, TASBot and Echo .json, .zbf, .kd, ReplayBot v2 (frames), xBot (frames).
Video needs ffmpeg.exe in the mod config folder or in PATH.

## Pathfinder

Open a classic level in normal mode and choose **Home > Pathfinder**. A macro is optional. The search runs in test mode from the start, can use the last recording and measured windows, and also tries an empty input sequence. F6 cancels. The progress bar reserves its final 10% for timing checks and verification. Best route shows the furthest level position reached. ETA uses recent gains. A dash indicates too little data or a stall. Corrections can rejoin a recorded suffix. Paired jumps provide a fallback when isolated edits fail. On stalls the search also retimes earlier holds, looking back up to twelve preceding presses while preserving later inputs. Ten minutes is a performance target. Search continues until a verified finish, cancellation or exhaustion of candidates. With checkpoints on, single-track searches test settled sections early and reuse checks only if the input history through their horizon matches. Repeated collisions in two-player levels also trigger edits on the other control channel. The game processes level physics, portals, slopes, triggers and modifiers. Shared duals use one track. Two-player classic levels use separate jump tracks with individual timing checks. Platformer movement is unsupported. A solution is not guaranteed.

The search first samples five-tick intervals with taps and holds, then explores individual ticks, paired jumps and earlier corrections. Successful lead times guide later obstacles. It favors fewer inputs and tests nearby timings three ticks to either side of a candidate. Before verification each press and release must independently survive shifts of -2, -1, +1 and +2 ticks through the next 144 ticks or the end. Failure sends the search back to that input regardless of later gains. These are local samples. They cannot establish a global minimum difficulty. Input changes are at least 12 ticks apart and consecutive presses at least 32 ticks apart. The planner rejects prolonged repetitive timing and sustained near-flat ship flight. Levels requiring those maneuvers may have no accepted solution.

Two successful full runs from the beginning must agree on the finish tick and sampled movement of both active players. On success, open **Macros** and select the new **Pathfinder** AFW file in the imported folder. The selected macro is preserved. Cancellation and unsuccessful verification leave no partial route in the list.

## Analysis

Use **Home > Analyze**, then **Replay** or **Frame Gaps**. In the editor, **Update windows** and **Undo repair** take their place.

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

Normal play never displays replay rings or counters. Editor windows remain independent.

## Optimizing a route

1. Use **Analyze** on the desired macro. Leave **Click, buffer and hold tests** and **Analyze timing patterns** enabled for both types of changes.
2. Choose **Home > Optimize** outside practice mode. F6 cancels. The optimizer checks the analyzed source from the beginning, then tests groups of skips, continuous holds and timing shifts that increased the following window in the measured samples. Failed groups are split. The search tries up to 48 groups.
3. When a change passes, the mod writes **Original** and **Optimized** AFW copies in the save folder under `importar`. The current macro is unchanged. Open **Macros**, load the desired copy and run **Analyze** to measure its actual windows. AFW copies keep fractional input times and bypass the import offset.

Complete runs must finish. A partial recording is checked only up to its recorded endpoint. The search verifies survival of combined changes, not a global optimum or a guaranteed increase in every window. If no group passes, no new macro is saved.

## Frame Gaps

Run a fresh full analysis after updating to 1.31.0. Old gap maps and unfinished analysis caches are kept on disk but no longer loaded. The map can play directly or after a matching replay.

Green marks areas occupied by surviving trials. Salmon marks areas reached only by trials that died. Red covers everything else, including untested areas. Blue tracks the actual replay. The red outline follows each active player's collision rectangle. Band counts and enabled window sounds remain active, without window rings.

Full play-mode analyses also test extra jump taps for P1 and, in independent two-player levels, P2 in released intervals of at least 48 physics ticks (0.2 seconds), including before the first press and after the last release. Additional presses are tested one at a time and never enter the saved macro, window statistics or notes. The map samples the analyzer's timing variations and survival deadlines. Green does not guarantee a full clear. Reanalyze old levels for salmon and dual coverage. Keep the .gaps file alongside the projection .bin when copying a saved analysis.


## Upgrading

Completed analyses and macros remain available. Interrupted analyses from earlier versions restart from scratch to avoid mixing old and new checks. Run Analyze again to populate the new Clicks results.
