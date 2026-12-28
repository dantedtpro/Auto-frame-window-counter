# one table for the in-game "!" help and for the Geode settings page
import json
def S(k,label,help,default,choices): return dict(k=k,t='string',label=label,help=help,default=default,ch=choices)
def B(k,label,default,help): return dict(k=k,t='bool',label=label,help=help,default=default)
def I(k,label,default,lo,hi,step,help): return dict(k=k,t='int',label=label,help=help,default=default,lo=lo,hi=hi,step=step)
def F(k,label,default,lo,hi,step,help): return dict(k=k,t='float',label=label,help=help,default=default,lo=lo,hi=hi,step=step)
def T(k,label,help): return dict(k=k,t='text',label=label,help=help,default='')
SECTIONS=[("Analysis",[
 S("precision","Precision","How each window is searched. Fast jumps to the edges and assumes the window has no gaps. Normal checks every step outward from your click. Max keeps looking past a failure to find split windows, and is the slowest.","Normal",["Fast","Normal","Max"]),
 S("subframe","CBF decimals","Measures windows in fractions of a frame by splitting the physics step, like Click Between Frames. 1/8 means steps of 0.125 frames. Finer steps take longer. Experimental.","Off",["Off","1/2","1/4","1/8","1/16"]),
 F("cbf-up-to","CBF decimals up to (frames)",2,1,20,1,"With CBF decimals on, only windows of this size or smaller are measured again in fractions. Bigger windows stay in whole frames, which is much faster."),
 B("fix-macros","Fix desynced macros",True,"If a macro or practice run dies on replay, moves single clicks by fractions of a frame until it passes, then measures it."),
 B("record-practice","Count practice runs",True,"Joins your practice attempts from checkpoint to checkpoint into one run that can be analyzed."),
 I("max-window","Max window (frames)",12,1,60,1,"Only used when the last band is open (like 10+): windows bigger than this are not shown. If the last band has an end (like 12-14), that end is the limit. Lower is faster."),
 I("survive-frames","Survive frames",120,1,2400,30,"How long the player must stay alive for an attempt to count as valid (240 frames = 1 second)."),
 I("margin-frames","Margin after next click",15,0,240,5,"An attempt is valid if it reaches the next click and survives these extra frames. Higher is stricter: in ship and spam it can turn small drifts into fake 1-frame windows."),
 B("flex-flight","Flexible ship windows",True,"In ship, wave and swing, a moved click also counts if moving its release with it (same hold time) or the next click too lets you survive."),
 B("adapt-next","Re-time next click",True,"If a moved click only dies after the next one, tries the next click up to 2 frames earlier or later, like a player would. Outside ship, wave and swing."),
 B("until-next","Count from next input",True,"On: the player must reach the next input and then survive the frames above. Off: the frames are counted from the tested click."),
 S("release-mode","Measure releases","Which releases get a window. Ship, wave, robot is where letting go matters.","Ship, wave, robot, swing",["Off","Ship, wave, robot, swing","All"]),
 B("checkpoints","Fast start",True,"Play mode only. Starts each attempt from a checkpoint just before the click, checking that it repeats exactly. Far faster on long levels."),
 B("hide-level","Hide level while analyzing",True,"Stops drawing the level during analysis, which makes it faster."),
 I("speed-ms","Analysis ms per frame",150,5,500,25,"Time spent analyzing for every frame drawn. Higher is faster but the game looks choppy."),
 B("done-sound","Sound when finished",True,"Plays a sound when an analysis ends."),
 B("projection-background","Projections: plain background",True,"Dark background behind the level during projections. Turn off if something looks covered."),
 B("projections-in-replay","Projections in replay",True,"The replay (and the video) ends with a title card and a second run on a plain layout showing the safe path: red for the centre, sky blue for the hitbox, green and white for the player."),
 B("auto-replay","Replay when finished",True,"When an analysis ends in play mode, the run is replayed right away with its frame windows."),
 B("weird-patterns","Find weird click patterns",True,"Checks each window with the previous click early, centred and late. Only when it changes, measures more positions and writes a note such as Rises after or Cycles."),
 B("reuse-previous","Reuse previous analysis",True,"When you analyze again in Normal or Max, starts from the edges already found and only checks around them. Turn off to measure everything from zero."),
 B("rejoin","Skip repeated gameplay",True,"Ends an attempt as soon as the player is exactly back on the original path. Much faster."),
 B("find-extra","Find unneeded clicks",False,"Also tries the level without each click and marks the ones you can remove."),
 B("route","Easiest route",False,"Tries each click early and late to see if the next window gets bigger. Slow."),
 B("chain","Chained windows",False,"Shows the range of the next window depending on where you hit the current click. Slow.")]),
("HUD",[
 B("overlay","Show HUD",True,"Turns the whole on-screen counter on or off."),
 B("tiers","Window counters",True,"Colored counters at the top left, one per window size."),
 S("band-order","Counter order","Which window size is listed first in the counter.","Big first",["Big first","Small first"]),
 B("band-colon","Counter colon",True,"Shows a colon after each band name."),
 F("band-gap","Counter column gap",14,0,80,2,"Space between the band names and their numbers."),
 F("band-spacing","Counter line spacing",1.0,0.7,1.8,0.05,"Space between counter lines."),
 B("band-highlight","Highlight last band",True,"The number of the band you just hit turns white and pulses."),
 B("show-ms","Last click ms and Hz",True,"Shows the last window in milliseconds and the frame rate at which it would be one frame."),
 F("ms-seconds","ms duration (s)",1.5,0.2,10,0.5,"How long the ms and Hz stay on screen."),
 B("show-precision","Level precision",True,"Precision at the bottom left, with the share reached so far."),
 S("precision-shows","Bottom number","Level shows the precision of the whole level. Running shows the precision of the clicks passed so far.","Level",["Level","Running"]),
 B("hud-in-gameplay","Show HUD while playing",False,"Also shows counters and rings during your normal attempts. Off: only during replays, videos and editor playtests."),
 B("show-notes","Notes",True,"Short explanations at the top right for clicks that change or have split windows."),
 F("note-seconds","Note duration (s)",3,0.5,15,0.5,"How long each note stays on screen."),
 F("scale","HUD scale",0.5,0.2,1.5,0.05,"Size of the counter text."),
 I("opacity","HUD opacity",200,30,255,15,"Transparency of the counter. 255 is solid."),
 B("markers","Rings on clicks",True,"Draws a ring with the window number where each click happens."),
 B("rings-after-pass","Rings appear when passed",True,"In play mode, each ring shows up only once you reach it."),
 B("rhythm-bar","Timing bar",False,"Rhythm bar that shows the next window coming. Practice mode and editor only."),
 I("bar-frames","Timing bar lead (frames)",120,30,480,30,"How far ahead the timing bar looks."),
 B("window-sound","Window sound",True,"Plays a sound when each frame window appears. Each size has its own sound."),
 F("sound-volume","Sound volume",1.0,0,2,0.1,"Volume of the window sounds."),
 B("death-report","Death reason",True,"Only when you die: how far off the failing click was. In ship, wave and swing it stays quiet unless your clicks match the macro pattern.")]),
("Video",[
 B("intro","Intro screen",True,"Title card before a replay and at the start of a video."),
 F("intro-seconds","Intro duration (s)",3,1,30,1,"How long the title card lasts."),
 T("intro-title","Intro title","Leave empty to use the level name."),
 T("intro-subtitle","Intro subtitle","Second line of the title card, for example who verified it."),
 B("intro-legend","Intro legend",True,"Lists every window color with its ms and Hz on the title card."),
 I("video-fps","Video FPS",60,30,240,30,"Frames per second of the recorded video."),
 I("video-height","Video height",1080,480,2160,360,"Vertical resolution of the video."),
 B("video-audio","Add level song",True,"Adds the song to the video. Sound effects are not recorded.")]),
("Editor",[
 B("editor-auto","Analyze after playtest",False,"Analyzes by itself when you stop an editor playtest."),
 S("reactive","When you edit","Mark only flags clicks as outdated. Recalculate measures them again. Repair also moves a click that now dies.","Repair",["Mark","Recalculate","Repair"]),
 I("repair-frames","Repair range (frames)",20,1,30,1,"How far Repair may move a click to survive.")]),
("Extra",[
 F("perfect","Frame perfect limit",1.0,0.0625,4,0.25,"Windows up to this size count as frame perfects."),
 I("import-offset","Macro offset (frames)",0,-8,8,1,"Added to every imported input. The analysis already tries small offsets by itself."),
 T("macro-folder","Extra macro folder","Paste the full path of another folder where you keep macros."),
 F("respawn","Precision: respawn (s)",1,0,5,0.5,"Respawn time added to every attempt in the precision formula."),
 I("target-hours","Precision: hours",24,1,1000,1,"Expected time to beat the level used by the precision formula."),
 F("nerve","Precision: nerves",0,0,1,0.001,"Nerve constant of the formula. 0 turns it off."),
 F("fatigue","Precision: fatigue",0,0,1,0.001,"Fatigue constant of the formula. 0 turns it off.")])]
KEYS=[("key-analyze","Analyze / cancel","F6","gameplay","Starts or cancels the analysis."),
 ("key-play","Replay / stop","F7","gameplay","Replays the analyzed run."),
 ("key-recalc","Recalculate outdated","F9","editor","Measures again the clicks affected by your edits."),
 ("key-video","Record video / cancel","F10","gameplay","Records the replay to MP4. Needs ffmpeg.exe.")]
m=json.load(open('mod.json'))
m['version']='v1.0.0'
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
out="// generated: key, type, label, help, choices, step, min, max\n"
for sec,opts in SECTIONS:
    for o in opts:
        t={'bool':'b','string':'s','int':'i','float':'f','text':'t'}[o['t']]
        out+=f"{{{c(o['k'])}, '{t}', {c(o['label'])}, {c(o['help'])}, {c('|'.join(o.get('ch',[])))}, {o.get('step',0)}, {o.get('lo',0)}, {o.get('hi',0)}}},\n"
open('src/Options.inc','w').write(out)
