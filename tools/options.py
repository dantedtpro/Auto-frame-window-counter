# one table for the in-game "!" help and for the Geode settings page
import json
def S(k,label,help,default,choices): return dict(k=k,t='string',label=label,help=help,default=default,ch=choices)
def B(k,label,default,help): return dict(k=k,t='bool',label=label,help=help,default=default)
def I(k,label,default,lo,hi,step,help): return dict(k=k,t='int',label=label,help=help,default=default,lo=lo,hi=hi,step=step)
def F(k,label,default,lo,hi,step,help): return dict(k=k,t='float',label=label,help=help,default=default,lo=lo,hi=hi,step=step)
def T(k,label,help): return dict(k=k,t='text',label=label,help=help,default='')
SECTIONS=[
("Window search",[
 S("precision","Search accuracy","How each window is searched. Fast jumps to the edges and assumes the window has no gaps. Normal checks every step outward from your click. Max stops after three misses. Deep scans the full range, including disconnected windows. Selecting Deep sets a 16-frame limit, quarter ticks up to 4 frames, flight releases and a 4-tick margin. It disables early rejoin. Manual edits last until you select Deep again.","Normal",["Fast","Normal","Max","Deep"]),
 I("max-window","Max window (frames)",12,1,60,1,"Deep always uses this search limit. Other profiles use the highest band limit unless the last band is open. Bands control which results are displayed."),
 S("release-mode","Measure releases","Choose which button releases to measure. All includes every mode. Press windows are measured separately.","Ship, wave, robot, swing",["Off","Ship, wave, robot, swing","All"]),
 S("subframe","CBF decimals","Measures windows in fractions of a frame by splitting the physics step, like Click Between Frames. 1/8 means steps of 0.125 frames. Finer steps take longer. Experimental.","Off",["Off","1/2","1/4","1/8","1/16"]),
 F("cbf-up-to","CBF decimals up to (frames)",2,1,20,1,"With CBF decimals on, only windows of this size or smaller are measured again in fractions. Bigger windows stay in whole frames, which is much faster."),
 F("perfect","Frame perfect limit (f)",1.0,0.0625,4,0.25,"Windows up to this size count as frame perfects.")]),
("Click checks",[
 B("find-extra","Click, buffer and hold tests",True,"Required means omission kills. Route means omission changes the path. Skip means no motion change. Buffer means an early press can wait. Keep means hold the previous press. A short tap dies for Hold and changes the path for Length."),
 B("weird-patterns","Analyze timing patterns",True,"Measure the next window after early, middle and late presses. Recheck unusual windows at the same timing without cached outcomes. Turn on Show variation notes to see the findings in replay."),
 B("route","Easiest route",False,"Tries each click early and late to see if the next window gets bigger. Slow."),
 B("chain","Chained windows",False,"Shows the range of the next window depending on where you hit the current click. Slow."),
 B("flex-flight","Flexible ship windows",True,"In ship, wave and swing, a moved click also counts if moving its release with it (same hold time) or the next click too lets you survive."),
 B("adapt-next","Re-time next click",True,"If a moved click only dies after the next one, tries the next click one frame earlier or later, like a player would. Outside ship, wave and swing.")]),
("Survival rules",[
 B("until-next","Test until next press",True,"On uses the next press plus the margin below. Deep uses the next press on the same control. Other profiles use one extra tick in flight. Off uses the fixed duration below. The last input uses the fixed duration."),
 I("margin-frames","Margin after next click",15,0,240,5,"An attempt is valid if it reaches the next click and survives these extra frames. Deep applies this margin in flight too. Long margins can attribute unrelated deaths to a click."),
 I("survive-frames","Fixed duration (frames)",120,1,2400,30,"Frames to survive after the tested input when there is no next press or Test until next press is off. 240 frames equal one second.")]),
("Analysis speed",[
 B("checkpoints","Verified checkpoints",True,"Play mode only. Starts each attempt from a checkpoint just before the click, checking that it repeats exactly. Far faster on long levels."),
 B("rejoin","Skip repeated gameplay",True,"Stops a trial after 12 consecutive physics ticks match the reference positions, vertical speeds and gravity after the changed input. Much faster."),
 B("reuse-previous","Reuse previous analysis",True,"Test previously measured edges first. Interior timings still require individual checks."),
 B("pathfinder-extreme","Pathfinder: extreme levels",False,"Use a finer press and release search. Require a one-tick margin on both sides instead of two. Stop after 300 seconds without progress. Two matching full runs are still required."),
 B("pathfinder-live","Pathfinder Live",True,"Watch current and failed paths, player tracks and the last collision during search. Overrides Hide level for Pathfinder only."),
 B("hide-level","Hide level while analyzing",True,"Stops drawing the level during analysis, which makes it faster."),
 I("speed-ms","Analysis budget (ms)",150,5,500,25,"Time to simulate trials before refreshing the screen. A larger value can speed up analysis but delays screen updates and cancellation. Accuracy stays the same."),
 B("done-sound","Sound when finished",True,"Plays a sound when an analysis ends.")]),
("Gameplay HUD",[
 B("overlay","Show HUD",True,"Show counters and timing details. Analysis progress remains visible when this is off."),
 F("scale","HUD scale",0.5,0.2,1.5,0.05,"Size of the counter text."),
 I("opacity","HUD opacity",200,30,255,15,"Transparency of the counter. 255 is solid."),
 B("death-report","Death reason",True,"Compare the latest input with the nearest measured window. One tick is 1/240 s. Missed shows time since closing. The last input may not be the cause."),
 B("rhythm-bar","Timing bar",False,"Rhythm bar that shows the next window coming. Practice mode and editor only."),
 I("bar-frames","Timing bar lead (frames)",120,30,480,30,"How far ahead the timing bar looks.")]),
("Band counters",[
 B("tiers","Window counters",True,"Colored counters at the top left, one per window size."),
 S("band-order","Counter order","Which window size is listed first in the counter.","Big first",["Big first","Small first"]),
 B("band-highlight","Highlight last band",True,"The number of the band you just hit turns white and pulses."),
 B("band-colon","Counter colon",True,"Shows a colon after each band name."),
 F("band-gap","Counter column gap",14,0,80,2,"Space between the band names and their numbers."),
 F("band-spacing","Counter line spacing",1.0,0.7,1.8,0.05,"Space between counter lines.")]),
("Timing and notes",[
 B("show-ms","Last click ms and Hz",True,"Shows the last window in milliseconds and the frame rate at which it would be one frame."),
 F("ms-seconds","ms duration (s)",1.5,0.2,10,0.5,"How long the ms and Hz stay on screen."),
 B("show-notes","Show variation notes",True,"Explain measured timing variations and split windows. A new note replaces the previous one."),
 F("note-seconds","Note duration (s)",3,0.5,15,0.5,"How long each note stays on screen."),
 B("show-precision","Level precision",True,"Precision at the bottom left, with the share reached so far."),
 S("precision-shows","Bottom number","Level shows the precision of the whole level. Running shows the precision of the clicks passed so far.","Level",["Level","Running"])]),
("Replay and sound",[
 B("auto-replay","Replay when finished",True,"Play the result immediately. Analyze gaps only plays the map without window bands or window sounds."),
 B("projections-in-replay","Frame Gaps in replay",True,"Show the matching map when a replay finishes or is stopped. Press Replay again to close the map."),
 B("projection-background","Dim map background",False,"Lightly dim the background behind Frame Gaps. Level decoration stays visible."),
 B("markers","Replay and editor rings",True,"Show window numbers at the click positions during replays and in the editor with Windows on. Hidden during normal attempts and Frame Gaps."),
 B("rings-after-pass","Reveal rings on click",True,"On reveals each ring when the replay reaches that click. Off shows all rings from the start."),
 B("window-sound","Window sound",True,"Plays a sound when each frame window appears. Each size has its own sound. Always silent in Analyze gaps only."),
 F("sound-volume","Sound volume",1.0,0,2,0.1,"Volume of the window sounds.")]),
("Intro screen",[
 B("intro","Intro screen",True,"Title card before a replay and at the start of a video."),
 F("intro-seconds","Intro duration (s)",3,1,30,1,"How long the title card lasts."),
 T("intro-title","Intro title","Leave empty to use the level name."),
 T("intro-subtitle","Intro subtitle","Second line of the title card, for example who verified it."),
 B("intro-legend","Intro legend",True,"Lists every window color with its ms and Hz on the title card.")]),
("Video export",[
 I("video-fps","Video FPS",60,30,240,30,"Frames per second of the recorded video."),
 I("video-height","Video height",1080,480,2160,360,"Vertical resolution of the video."),
 B("video-audio","Include level song",True,"Mix the downloaded song into the exported video. Window sounds use the separate Replay and sound controls.")]),
("Macros and editor",[
 B("record-practice","Count practice runs",True,"Joins your practice attempts from checkpoint to checkpoint into one run that can be analyzed."),
 T("macro-folder","Extra macro folder","Paste the full path of another folder where you keep macros."),
 I("import-offset","Macro offset (frames)",0,-8,8,1,"Added to every imported input. The analysis already tries small offsets by itself."),
 B("fix-macros","Fix desynced macros",True,"If a macro or practice run dies on replay, moves single clicks by fractions of a frame until it passes, then measures it."),
 B("editor-auto","Analyze after playtest",False,"Analyze a new editor playtest only when there are no results yet."),
 S("reactive","After an editor change","Mark flags affected clicks. Recalculate tests them again. Repair only shifts inputs on manual Update windows. Automatic checks never edit the macro. Use Undo repair to restore it.","Repair",["Mark","Recalculate","Repair"]),
 I("repair-frames","Repair range (frames)",20,1,30,1,"How far Repair may move a click to survive.")]),
("Precision score",[
 F("respawn","Precision: respawn (s)",1,0,5,0.5,"Respawn time added to every attempt in the precision formula."),
 I("target-hours","Precision: hours",24,1,1000,1,"Expected time to beat the level used by the precision formula."),
 F("nerve","Precision: nerves",0,0,1,0.001,"Nerve constant of the formula. 0 turns it off."),
 F("fatigue","Precision: fatigue",0,0,1,0.001,"Fatigue constant of the formula. 0 turns it off.")])]
KEYS=[("key-analyze","Analyze / cancel","F6","gameplay","Starts window analysis or cancels the active analysis or Pathfinder search."),
 ("key-play","Replay / stop","F7","gameplay","Replays the analyzed run."),
 ("key-recalc","Recalculate outdated","F9","editor","Measures again the clicks affected by your edits."),
 ("key-video","Record video / cancel","F10","gameplay","Records the replay to MP4. Needs ffmpeg.exe.")]
m=json.load(open('mod.json'))
m['version']='v1.49.0'
m['description']="Measures frame windows by replaying your run or a macro. For practice and analysis only."
st={}
for n,(sec,opts) in enumerate(SECTIONS):
    st[f"title-{n}"]={"type":"title","name":sec}
    for o in opts:
        e={"name":o['label'],"description":o['help'],"type":'string' if o['t']=='text' else o['t'],"default":o['default']}
        if o['t']=='string': e['one-of']=o['ch']
        if o['t'] in('int','float'): e['min'],e['max']=o['lo'],o['hi']
        st[o['k']]=e
st["title-keys"]={"type":"title","name":"Hotkeys"}
for k,n,d,c,h in KEYS: st[k]={"name":n,"description":h,"type":"keybind","default":d,"category":c}
m['settings']=st
json.dump(m,open('mod.json','w'),indent=2)
c=lambda s:json.dumps(s)
out="// generated: key, type, label, help, choices, step, min, max, section\n"
for sec,opts in SECTIONS:
    for o in opts:
        t={'bool':'b','string':'s','int':'i','float':'f','text':'t'}[o['t']]
        out+=f"{{{c(o['k'])}, '{t}', {c(o['label'])}, {c(o['help'])}, {c('|'.join(o.get('ch',[])))}, {o.get('step',0)}, {o.get('lo',0)}, {o.get('hi',0)}, {c(sec)}}},\n"
open('src/Options.inc','w').write(out)
