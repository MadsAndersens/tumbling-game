# Play the tumbling game

## Start it

Download it for Windows, Mac or Linux: [README](README.md#download). Or [build it yourself](README.md#build-it-yourself).

After a later `git pull`, `cmake --build build -j` and `./build/tumbling_game` are enough. If CMake
complains, delete `build/` and run all the lines again.

## The menus

The game opens on the title screen. Arrow keys and Enter (or the mouse), Esc goes back.

- **Career**: your own tumbler, from the air track up to the World final. You give it a name and choose how it looks; then
  its menu has everything that belongs to it:
  - **Training** in your local gym, for XP.
  - **Competition**: five of them, and a medal in one opens the next. The Gym open and the Regional air track cup are on the air track with five skills; the Club cup, the National championship and the World final are on the eight-skill track. Each is in its own hall, from your gym to the big world championships arena. Two finals of one pass; the best four of the first go on, and a salto you have shown does not count again.
  - **Upgrades**: spend the XP on your tumbler (see below).
  - **Lessons**: the same as under Learn the controls, but each pays XP the first time.
  - **Your tumbler** and **Best passes** of this career.
  - **All careers**: up to eight, each with its own tumbler, XP, upgrades, medals and best passes. Start a new one, R renames, Backspace deletes (it asks first).
- **Free play**: tumble as you like in your local gym with the world-class tumbler, on either track. Every pass gets a score, nothing here counts for a career, and it has its own tumbler and best passes.
- **Learn the controls**: eleven short lessons, one key at a time, up to the Miller. A cue at the top says what to press now; the lessons run slowed down from the round-off on (Settings turns that off).
- **Freestyle**: tumble over a setup of air tracks, mini-tramps, a double mini and mats. Pick a ready-made one, build your own or let the game surprise you (see below). Only in a game you build yourself for now, not in the downloads.
- **Scoreboard**: the best free-play passes of everybody who sent one, a list for each difficulty. Enter plays a pass again, Left / Right changes the list. Not in the downloads yet.
- **Settings**: sound, difficulty, your own keys, full screen and more.

A career and free play each have:

- **Best passes**: your eight best with their replays and the difficulty you played them on, and your records.
- **Your tumbler**: man or woman, seven heads each, hair colour, skin, clothes, patterns and colours. Tab changes to the style: high or low whips, how arched the whips and layouts are, tight or open pikes and tucks, knees and arms, or one of six ready-made styles. You see each change at once and it is kept for next time. The style changes how it looks; timing, difficulty and the marks stay the same (high whips do take longer and travel more slowly). How far each style slider goes for your own tumbler depends on his upgrades, see below.

**Sending a pass to the scoreboard.** After a free-play pass on the eight-skill track, press S. The game shows what it
sends and under which name, and sends nothing before you choose **Send**. The name is made up of two words and a number
("Clever Otter 42"); press **Another name** until you like one. The scoreboard gets the name, the keys you pressed, the
difficulty, the version of the game and the date, and plays the pass again to work out the score, so it can take up to an
hour or so before you see it. It keeps your best pass on each difficulty. Falls, passes in slow motion and passes where you changed
the difficulty on the way don't count. Backspace on the scoreboard deletes all your passes there (it asks first).

After a pass: Space = go again, P = replay, Left / Right = the marks for each skill, Esc = menu.
In a replay: Space = pause, Left / Right = wind, Up / Down = speed, C = camera.
Esc in a pass = pause. F11 = full screen.

Progress from before there were several careers becomes a career called "My career", with everything in it. R under All careers
gives it a better name.

**Update game**: in a downloaded game this button appears at the top right when a new version is out. It downloads
it and starts the game again; your progress stays. Settings > Look for updates turns it off.

**XP and upgrades.** Your tumbler starts as a club tumbler. Every pass in
training or a competition earns XP: more for a higher score and harder skills, half
after a fall, and a bonus the first time you land a skill. The harder the difficulty, the more of it: 30 % less on
Easy, 40 % more on Hard, for passes, new skills and places in a competition. The score itself is the same on every
difficulty. If you change it on the way, the easiest one counts. A last salto that
ends with the hands on the mat pays nothing for its difficulty: he has not landed it yet. A
competition pays for your place at the end, a lesson the first time you do it in the career. Under
Upgrades (or U after a training pass) you spend it on five qualities, ten steps each:

| Quality | What it does |
|---|---|
| Run-up speed | faster into the round-off and through the whips |
| Strength | more height from the same speed |
| Rotation | turns and twists faster |
| Technique | timing forgives more, and he keeps more speed out of skills and whips |
| Style | cleaner lines: the judges take less off |

**Upgrades open the style, too.** Under Your tumbler, Style, the thick part of each line is
what he can do now; select a line to see which upgrade opens the next bit. Every two
levels open a quarter of the way, and from 8 on all of it is open. You may choose a ready-made style that
is beyond him: he does as much of it as he can, and more with each upgrade.

| Style | Opened by |
|---|---|
| Low, fast whips | Run-up speed and Technique |
| High whips | Strength |
| Arched whips | Technique |
| Hollow layouts | Strength |
| Arched layouts, knees together in the tuck | Style |
| Tight pikes and tucks, arms close in layouts | Rotation |

Flat whips, open pikes and tucks, wide arms and knees apart are open from the start, and so
are all looks. The lessons and the world-class tumbler fly the whole style.

**The air track and the eight-skill track.** A career begins on the air track. It
sends his saltos higher than the real track, and there is more time for every key,
and a pass is five skills. You open the eight-skill track with a medal in the
Regional air track cup and enough upgrades: Run-up speed 3, Strength 3, Technique 3
and Rotation 2. The Upgrades screen shows what is missing. After that you choose the
track for training there.

With all steps he is the world-class tumbler. No skill is locked: a beginner may
try a Miller, and comes up short. Free play has the world-class tumbler from the start, on
both tracks. The lessons always use him too; the first five are on the air track.

How a pass is scored (FIG Code of Points 2025-2028): difficulty adds up what he
lands, with +1 for each skill worth 4.4 or more after the first. Execution starts from
20 for eight skills (two less for each one missing); six judges take off up to
0.5 per skill and the two middle marks count. The kick-out, the height, the
body line and the landing decide. A fall costs 2 and the skill. The pass has to
end with a salto on the mat, more than eight skills cost 2. In training a pass
without a last salto costs nothing; in a competition it costs 2.

The pass fits itself to the track: the whips before the eighth skill stretch
or shorten a little (at most 0.4 m each) so the eighth takes off 0.8-2.85 m
before the mat. A double mid-track let go cleanly keeps its speed and fits; a
short or late one may not, and then the pass ends where it really ends.
Takeoff timing decides the height of a salto: Space just as his feet come
down is Perfect; early = high, short and slow to turn; late = long and low.

**Freestyle: your own setup.** The list shows each setup in the hall as you go through it.
Enter = tumble on it, E = change it (a ready-made one is copied first), Backspace twice = throw
one of your own away. You can keep eight. "Surprise me" puts one together by chance: Enter =
another one, T = tumble on it, E = keep it and change it.

In the builder you put the pieces straight onto the floor of the hall:

- Click a card below: the piece follows your mouse over the floor. Click where you want it, and the others make room.
  Esc lets go of it. He tumbles straight ahead, so the pieces always snap into one row.
- Click a piece that lies there to change it. Pull the arrows at its end to make it longer or shorter, the arrows
  above it to raise or lower it.
- Drag a piece along the row to move it, or away from the row to take it out.
- To look round: drag the bare floor, turn with the right mouse button, and come closer with the wheel. Or hold W, A, S
  and D to move and Q and E to turn.
- "Undo" takes back the last change, "Tumble on it" starts.

The pieces have keys too: Tab goes to the next one, 1 to 4 put a card's piece behind it, Left / Right
change its length, Up / Down its height, Backspace takes it away, Z is undo and Space tumbles.

A setup starts with a run-up and ends with a landing mat, at most 54 m in all.
In between goes what you like. Straight into a mini-tramp he runs on the hall floor, everywhere else on a strip as high as the track.

| Piece | Length | Height |
|---|---|---|
| Run-up | 12 to 28 m; 25 m to a trampoline, 14 m to a track, if you don't change it | |
| Track (sprung) or air track | 4 to 26 m | 0.3 m on the floor, piled up to 0.6, 0.9 or 1.2 m |
| Mini-tramp | 1.25 m | up to 0.75 m at the far edge |
| Double mini | 3.5 m | up to 0.7 m, flat from there |
| Landing mat | 6 to 10 m | 0.3 or 0.6 m |

He needs a trampoline to get up onto something higher.
To a trampoline he runs as far as the run-up is long. A shorter one gets him there sooner; the speed on the bed is the same.
The landing mat is soft: he sinks into it, deeper the harder he lands, and deeper into the 0.6 m one.
If something does not fit, the builder says what. A setup of yours that is too long (the first builder let you make those) opens in the builder when you choose it. Setups are kept with your progress. In freestyle
the world-class tumbler does the pass, in your looks; it gets marks and a replay, but no XP and no place among
your best passes, because everything is higher off a trampoline.

If a trampoline comes right after the run-up (or after at most 8 m of track) he jumps off it into a front salto:

| When | Keys | What happens |
|---|---|---|
| Feet on the bed | Space | takeoff: the better the timing, the higher (a bar at the bottom fills up) |
| In the front salto | Left, Left + Down, Up, or nothing | tuck, pike, tight straight, layout; let go = he opens, as on the track. The longer you hold it the more somersaults: with a well-timed takeoff up to four tucked and three straight (Up let go within about 0.65 s: two) |
| | tap Shift | a half twist: he lands backwards and goes on into whips. He makes it as he is head down, not at once: tapped while he is tucked or piked in the last somersault (half out), straight in the one he is in. Tapped in the air before you hold the tuck or pike he makes it first and folds after it (half in) |
| | hold Shift | he keeps twisting, as on the track, and faster once you let go of the shape key. Forwards he always finishes on a half (1/2, 1 1/2, 2 1/2), so he lands backwards |
| | no half twist | he lands forwards and goes into a round-off by himself |

Every other setup begins with a round-off, with Space in the run-up as always. After that the keys are
those of any pass. If a trampoline comes later in the pass, the whips take him onto it by themselves, or a salto that
takes off up to about four metres in front of it (a double straight, say) comes down on its bed. It throws
him up into the highest salto of all, 1.7 s and more in the air: hold the tuck for a double, longer for a triple, longest for a quadruple. Space as his
feet touch the bed is the takeoff here too; without it he still goes up.

## Keys in a pass

These are the default keys. Settings > Controls changes any of them: a key does one thing at a time
(giving it to another action swaps the two), "Back to the default keys" undoes it all, and your keys are
kept with your progress. Esc, Enter, F1-F5 and F11 stay as they are, and the menus always work with the
arrows, Enter and Esc. The lessons and the hints on screen show your own keys.

| When | Keys | What happens |
|---|---|---|
| Ready | Space | start the run-up |
| Run-up | Space | round-off at the next step that fits (no press: two more steps, then he goes anyway) |
| Whips | nothing | whips run by themselves and build speed |
| Before a landing | Space | take off into a salto from that landing |
| | - (minus, or Keypad -) | back handspring instead, off the coming landing (Space + Down does it too). Press it on a whip, in the run-up or in the round-off; Up is always the straight position |
| In the salto | nothing | layout: he opens and kills the rotation (a single) |
| | hold Left | tuck: he keeps turning; let go = kick-out. Single if let go early, double at about 0.6-0.75 s, triple at about 1.0 s (needs 5 whips, or straight out of a clean double). On Easy a triple also works on the way, after two whips or more: hold it until he lands, he comes in a little short and goes on |
| | hold Up | tight straight with a slight arch: more rotation, double layout at about 0.85-0.95 s (needs 3 whips). At full speed with Space on the beat: double layout at about 0.6 s, triple layout at about 1.2 s |
| | hold Left + Down | pike (held long: double back pike) |
| | hold Shift | twist, on its own key: Shift alone = a single that keeps twisting (2 twists out of the round-off, 3 after 2-3 whips, 4 after 4); a tap = a full (a half onto the mat) |
| | Up + Shift | about one twist per somersault: full-full (let go about 0.8 s) |
| | Left + Shift | the same in the tuck: full-full at about 0.5-0.7 s, and at full speed with Space on the beat full-full-full (3 saltos, 3 twists) at about 1.2 s |
| | let go of Up, keep Shift | he twists faster: the earlier Up goes, the more twists and the more evenly they are spread. On the mat after 5 whips, Up let go at 0.15-0.35 s = Killer (2 saltos, 4 twists), at 0.45-0.7 s = Miller. For the smoothest Miller let go of Up at 0.2 s and of Shift at about 0.9 s. Pressing Up again on the way keeps it going: he goes for the somersault once more and keeps the twist |
| | change keys | any shape at any time: tuck a double straight that runs short; pike can't twist (Shift snaps him straight); the last key let go is the kick-out |
| | KICK OUT cue | a bar closes in from both sides; let go as it closes on the middle line (aim for it, don't wait for it): mid-track he lands a little over-rotated and keeps his speed into the whips; on the end mat he lands square |
| Any time | A | difficulty Easy / Medium / Hard, also in Settings (Hard: tight timing, no KICK OUT bar outside the lessons, no twist rounding) |
| | K | show the keys you hold, lit (checks that your keyboard sends every combination) |
| | C | camera: side, follow from behind, straight behind, from ahead, low, judges |
| | Z or mouse wheel | zoom in and out |
| | T / G / M / R / H / Esc | slow motion / graphics quality (low, medium, high; starts on medium) / sound off and on / back to ready / help / pause |
| | F1-F5 | demo passes |

Kick-out: on the beat = clean (best speed after). Too early = short: a high,
wobbly whip and less speed. Too late = over: a forced back handspring. Only right
between two counts is it a fall. The counter top right shows the somersaults
so far and what he lands if you let go now (short / over, red "fall"). The pass ends on the landing mat, on a half twist or
a fall.

In a competition pass R, P and the demo keys do nothing: the pass counts as it is. There is no slow motion (T) either. If you change the
difficulty during a pass, it counts as the easiest one it had.

Your progress is kept in the folder below, and F12 saves a picture there. A downloaded game writes `log.txt` there too, which helps when
you report a bug:

| System | Folder |
|---|---|
| Windows | `%APPDATA%\Power Tumbling` |
| Mac | `Library/Application Support/Power Tumbling` in your home folder |
| Linux | `~/.local/share/power-tumbling` |

## Known limits

- With two or more handsprings in a pass, or a badly timed double in the middle, the pass can end up to
  about 1.5 m before the landing mat. That costs a little in the marks.
- The last salto stays in the air a little longer than in real life (about 1.5 s; filmed ones 0.8 to 1.3 s).
- At full speed (three whips on Easy, four on Medium, six on Hard) and with Space right on the beat, in the middle of Perfect, he goes a little higher in the last salto: just enough for a triple layout or a full-full-full.
- On Easy and Medium a last salto let go much too late slows down in the air and still lands.
- The Windows and Linux downloads are tested by scripts, not yet widely by players.
