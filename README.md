# Auto Frame Window Counter v1.23.0

Practice and analysis only. Do not use it for records.

1. Play a level (no practice mode), or pause > logo button > Macros and pick a file.
2. Press Analyze. When it ends, the replay shows every frame window.
3. Every option has a "!" (menu) or info button (Geode settings) that explains it.

Editor: analyze the level in play mode, open it in the editor, pause and tap "Windows: On". Moving objects re-measures and repairs only the affected clicks.

Quick check (Home): analyzes and replays without saving anything or leaving windows in the level.

Macro formats: .gdr2, .gdr, .gdr.json, .mhr.json, TASBot and Echo .json, .zbf, .kd, ReplayBot v2 (frames), xBot (frames).
Video needs ffmpeg.exe in the mod config folder or in PATH.

## Framegaps

Run a full analysis. With **Projections in replay** enabled, playback proceeds from the regular replay to Accurate Gaps and then Framegaps. **Home > Projections** starts directly with Accurate Gaps and also continues to Framegaps.

Green marks areas occupied by surviving trials. Salmon marks areas reached only by trials that died. Red covers everything else, including untested areas. Blue tracks the actual replay. The red outline follows each active player's collision rectangle. Band counts and enabled window sounds remain active, without window rings.

The map samples the analyzer's timing variations and survival deadlines. Green does not guarantee a full clear. Reanalyze old levels for salmon and dual coverage. Keep the .gaps file alongside the projection .bin when copying a saved analysis.
