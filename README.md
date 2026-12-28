# Auto Frame Window Counter v1.26.0

Practice and analysis only. Do not use it for records.

1. Play a level (no practice mode), or pause > logo button > Macros and pick a file.
2. Press Analyze. When it ends, the replay shows every frame window.
3. Every option has a "!" (menu) or info button (Geode settings) that explains it.

Editor: analyze the level in play mode, open it in the editor, pause and tap "Windows: On". Moving objects re-measures and repairs only the affected clicks.

Quick check (Home): analyzes and replays without saving anything or leaving windows in the level.

Macro formats: .gdr2, .gdr, .gdr.json, .mhr.json, TASBot and Echo .json, .zbf, .kd, ReplayBot v2 (frames), xBot (frames).
Video needs ffmpeg.exe in the mod config folder or in PATH.

## Reading Clicks

**Options > Click checks > Required clicks and buffers** is on by default. Run Analyze again for these results. Each trial changes a temporary copy of the input list.

- **Required** means removing the press and its matching release caused a death during the trial.
- **Skip** means that trial survived. The test normally runs to the next press of the same button by the same player plus the fixed duration, up to the recorded end. It can finish earlier when the path rejoins the reference. Skipping several clicks together may still fail.
- **Hold** means you can replace a timed press by holding the preceding press. The trial removes the intervening release and the next press for the same player and jump button. It keeps the final release. A required click may be replaceable this way even when the jump timing changes.
- **Buffer** means an early press can wait for the action. The fallback test presses 2 to 6 ticks early, keeps the recorded release and checks for a delayed response or reproduction of the original action. It rejects immediate movement changes. These are sampled tests, not a measurement of the entire buffer range.
- **Untested** means no skip result is available, including older analyses and partial editor recalculations.

A replay ending or being stopped clears both the window rings and the counters. They stay off during normal play in this level session. To explicitly restore gameplay counters, toggle **Options > Gameplay HUD > Counters during gameplay** in the mod menu. Editor windows remain independent.

## Optimizing a route

1. Use **Analyze** on the desired macro. Leave **Required clicks and buffers** and **Analyze timing patterns** enabled for both types of changes.
2. Choose **Home > Optimize** outside practice mode. F6 cancels. The optimizer checks the analyzed source from the beginning, then tests groups of skips, continuous holds and timing shifts that increased the following window in the measured samples. Failed groups are split. The search tries up to 48 groups.
3. When a change passes, the mod writes **Original** and **Optimized** AFW copies in the save folder under `importar`. The current macro is unchanged. Open **Macros**, load the desired copy and run **Analyze** to measure its actual windows. AFW copies keep fractional input times and bypass the import offset.

Complete runs must finish. A partial recording is checked only up to its recorded endpoint. The search verifies survival of combined changes, not a global optimum or a guaranteed increase in every window. If no group passes, no new macro is saved.

## Framegaps

Run a full analysis. With **Projections in replay** enabled, playback proceeds from the regular replay to Accurate Gaps and then Framegaps. **Home > Projections** plays only Accurate Gaps. **Home > Framegaps** plays only Framegaps.

Green marks areas occupied by surviving trials. Salmon marks areas reached only by trials that died. Red covers everything else, including untested areas. Blue tracks the actual replay. The red outline follows each active player's collision rectangle. Band counts and enabled window sounds remain active, without window rings.

Full play-mode analyses also test extra P1 jump taps in released intervals of at least 48 physics ticks (0.2 seconds), including before the first press and after the last release. Additional presses are tested one at a time and never enter the saved macro, window statistics or notes. The map samples the analyzer's timing variations and survival deadlines. Green does not guarantee a full clear. Reanalyze old levels for salmon and dual coverage. Keep the .gaps file alongside the projection .bin when copying a saved analysis.


## Upgrading

Completed analyses and macros remain available. Interrupted analyses from earlier versions restart from scratch to avoid mixing old and new checks. Run Analyze again to populate the new Clicks results.
