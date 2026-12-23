# Power tumbling simulation core (C++17)

A physics core for a power tumbling game in which you control a tumbler doing
8 skills: round-off, back handspring (flic-flac), whip, back tuck, back
layout, full twist, double full and double back tuck. Realism comes first, so
the skills are driven by physics, not animation. The athlete moves their
joints, and the somersaults, twists, heights and landings follow from
momentum, gravity and the track.

No dependencies beyond a C++17 compiler and CMake. Python 3 with matplotlib
is only needed for the optional plotting tools.

```bash
cmake -S . -B build && cmake --build build -j
ctest --test-dir build --output-on-failure        # physics unit tests
./build/validate                                  # comparison with published data (Markdown)
./build/tumble_cli round_off back_handspring back_layout --frames pass.json
python3 tools/make_viewer.py pass.json pass.html  # 3D replay in a browser
python3 tools/render.py pass.json pass.png        # side-view strip per skill
```

## Model

| Part | What it does | Source of numbers |
|---|---|---|
| Body (`body.cpp`) | 16 rigid segments: pelvis, abdomen, thorax, head+neck, and upper arm, forearm, hand, thigh, shank and foot on each side. Joints have flexion, abduction and rotation. | de Leva (1996) adjusted Zatsiorsky–Seluyanov tables for males: mass fractions, COM positions and radii of gyration, taken from the BMClab data file. Segment lengths are from de Leva and could not be checked against the paper. Shoulder and hip widths, ankle height and heel position are guesses (marked in the code). Default athlete is 62 kg and 1.68 m (guess for an elite male tumbler). |
| Dynamics (`sim.cpp`) | Hybrid 3D multibody model (Kane's method). Hip, knee and ankle flexion are torque-driven forward dynamics; shoulder flexion is torque-driven too while the hands are on the floor. All other joints follow the motor program (Yeadon-style angle driving). Root translation and rotation are free. Integrated with RK4 at 0.4 ms (the same step the tuner uses). Landing mat: hysteretic foam (30% of the loading force while it recovers), damped shear. | Exact rigid-body mechanics. |
| Muscles (`torques.cpp`) | Each torque-driven joint has flexor and extensor torque generators. Activation tracks the motor-program target (PD law), limited by a Hill torque–velocity curve (concentric) and 1.4× isometric (eccentric), plus passive range-of-motion stops. The ankle has a series elastic element: the joint torque is carried by a tendon spring in series with the contractile element. | Ankle series stiffness 465 N·m/rad from Yeadon & King (2002). Isometric strengths and the Hill curve shape are guesses of the same order as Wilson, King & Yeadon (2006). |
| Motor program (`motor.cpp`) | Each joint degree of freedom moves along C1-continuous cubic transitions toward targets set by the skill technique or the player. A new target starts from the current angle and rate. Joint speed is capped at 18 rad/s. | Speed cap is a guess. |
| Track (`sim.cpp`) | Foot contact points (heel, ball and toe) press through stiff sole springs onto one lumped track spring, solved as a conservative series-spring system. Friction is a tangential spring limited to μ = 1. The last element lands on a soft, damped landing mat. | Track springs: Yeadon & King (2002), 75,528 N/m vertical and 57,052 N/m horizontal. Sole, hand and mat springs are guesses. |
| Strength check (`loads.cpp`) | Inverse dynamics gives the net moment at every joint from the motion and ground forces (15 ms low-pass). Peak moment divided by a strength limit flags superhuman technique, and the tuner penalises it. | Strength limits are order-of-magnitude guesses. |
| Skills (`skills.cpp`) | Each skill is a technique that reacts to touchdown, takeoff, hand contact and progress through the flight. The player issues `Tuck`, `Open` and `Twist` inputs, and the autopilot issues the same inputs at good times. | Technique values are tuned (`tools/tune_all.sh`, `src/tuned_params.inc`). |
| Autopilot (`skills.cpp`) | Adaptive. **Spotting:** before the final landing it simulates the rest of the flight ahead and picks when to open and how high the arms go, aiming for 75–135 kg·m²/s of angular momentum about the feet at touchdown (the range where landing-only simulations stick). **Landing:** feet set flat, legs yield like dampers until the fall is stopped, then hold the squat. **Takeoff look-ahead:** at each touchdown on feet or hands it simulates variations of the contact technique and keeps the best: a final salto aims for its tuned takeoff, a linking element for the touchdown state the next element was tuned from. | Landing window from simulation sweeps; mat foam hysteresis and stiffness are guesses. |
| Twisting | One arm comes down before the other, plus a little lateral bending, which tilts the body out of the somersault plane (Yeadon 1993). A small friction-limited twisting torque from the feet at takeoff adds contact twist. The arms fold in front of the chest (forearms crossed) to speed the twist and open sideways to stop it. | Physics plus the tuned timing. |
| Tuck | Hips about 130°, knees 140°, hands grabbing the shins. | Joint angles are guesses; the arm angles come from a grid search that puts the hands on the shins. |

## What is validated

See [VALIDATION.md](VALIDATION.md). In short:

- **Unit tests (`tests/test_physics.cpp`):** angular and linear momentum are conserved in flight to machine precision with arbitrary 3D joint motion, and the COM follows the exact parabola. Energy is conserved for a torque-free rigid body, and the series-spring track conserves energy when undamped. Tucking speeds up rotation by exactly the inertia ratio. Standing ground reaction equals body weight. Inverse-dynamics shoulder moment matches the static hand calculation, and the motor program is C1-continuous and respects its speed cap. The whole-body moments of inertia match the research reference (de Leva based) within 15%.
- **Published data:** layout and double back takeoffs start from the touchdown states measured by Yeadon & King (2002), and their takeoff velocity, angular momentum, contact time and peak force are compared with Yeadon & King (2002), Geiblinger et al. and Mkaouer et al. (2013).

## The round-off

`src/round_off_motion.inc` holds one whole-body movement: the last running step, hurdle, back foot, front foot, first and second hand, and both feet landing. `roundOffMotion()` (`motion.hpp`) gives it on one time base: t = 0 when the first hand touches, first palm at x = 0, and the floor times as named events.

- **Source:** traced from side-view broadcast footage of a World Championships final (25 frames a second, single camera). The camera was solved from the background and the mat edges, the body was fitted to every frame with this engine's segment lengths, with the feet and hands held still on the floor and the free flights ballistic. Arm width, the turn and the square landing were checked against end-on replays. Rights to the footage haven't been cleared; look into that before selling the game.
- **Speed:** traced at a 6.5 m/s run. `PassController::reset(approachSpeed)` plays it at approachSpeed / 6.5, between 0.85 and 1.1.
- **Handover:** the simulator is driven with `stepKinematic` until `feetDown`, then keeps the pose, speeds and angular momentum it has.
- **Forearm turn:** the elbow's third angle turns the forearm and hand about the forearm's length. 0 is palm forward when the arm hangs; the resting value `kForearmNeutral` (-80°) is thumb forward, about -170° is palm back. Clips that have 0 throughout are read as neutral.
- **Other movements:** `motionFromTable()` turns any table made by `clip2inc.py` into the same `RefMotion`; the game's run-up uses it.
- **Change it:** edit the clip (JSON, the format is in `motion.hpp`), then run `python3 tools/clip2inc.py round_off.json src/round_off_motion.inc RoundOff`.

## How a pass is played

The game plays every element from a clip and works out the flight between two contacts (`PassController` in `skills.cpp`). The older simulated techniques still exist; they run where there is no clip, and `test_physics` and VALIDATION.md are mostly about them.

- **Clips (`clips/*.clip`):** one per skill, plus one per join where a skill ends or starts differently next to another (`<skill>__to__<next>`, `<previous>__<skill>`; `__to__salto` = into any salto, `__to__exit_short` / `__to__exit_over` = a big skill that comes down short or turns too far). `clipFor2()` picks the one that fits. After adding or changing one, run `python3 tools/clips2inc.py`.
- **Contacts** follow the clip, with the planted feet or hands held on the floor by inverse kinematics (`kinStart`, `kinStep`, `kinFinish`). His knees bend and stretch as in the clip and the track gives as much as that leaves.
- **Over the feet at his own speed:** a clip's contact fits the speed it was made with; he comes in with anything from 2 to 7 m/s. So he lands more upright when he is slow (`aheadFor`), stays on the floor as long as his speed needs (0.1 to 0.12 s, `kinLate_`), leaves it leaning further back or forward where that is not enough (`kinEnd_`), and the COM goes from the one speed to the other without a rush or a stop in between (`kinEvenPath`).
- **Flights (`planFlight`)** follow the clip's joint angles, stretched to the time the takeoff speed gives. The turn is worked out so that he lands in the first pose of the next element: from momentum conservation for untwisted saltos (`planeTurn`), and along the clip's own somersault, lean and twist for twisting ones (`clipTurn`). A tumbler has only so much somersault momentum (`LyMax`): with too little height he comes down short.
- **Free choice:** `setElement()` may be called until just after the landing before that element (`kLateChoice`, 0.08 s). The flight is planned again for it; in the air the spin can change only a little (`lateSpin`) and no joint goes faster than a gymnast can (`jointPace`); what he has no time for he finishes on the floor. In the last 0.045 s (`lateKeep`) he comes down as he was going to. Chosen then or after the touchdown, the contact begins where the clip is as far over the feet as he is, and lasts long enough for hips, knees and arms to get to the takeoff, up to 0.13 s. A weak whip after a double (`punch` under 0.5, for "nothing picked yet"), or one picked at the last moment, starts as out of another whip, so that he is ready for anything (`likeOutOfWhip`).
- **Timing:** `punch` (1 perfect, 0.2 bad) and `punchDir` (-1 early, +1 late) cost height and turn the salto short (early) or over (late), more for harder ones (`gradeRot`, `lateTurn`). A salto decided in the air only loses height by it, 3 to 6 % of its time (`freeOff`). On the mat he sticks, takes a step, or falls: down on hands and knees when short, sitting down and rolling back when over. In a fall the arms give way no faster than joints go (`armsOffFloor`), the legs fold without a jerk and the feet stay where they are.
- **Decided in the air (`SkillId::Salto`):** the way the game plays saltos. Only the takeoff is picked. From then on two things count: the shape that is held (`hold(Shape)`, nothing held is `Shape::Open`) and the twist (`input(TwistHold)`, `input(TwistRelease)`). Either may change at any moment and as often as the player likes (`keysChanged`); the last key let go is the kick-out. `air()` tells the screen what letting go of everything now would become, and `saltoName()` what he did.
  - *Held:* nothing = a layout, `Tuck`, `Pike`, or `Tight` (straight, arms in, slightly arched). A shape brings its own momentum (`momentumIn`) and pose (`heldPose`), and he turns as those two make him (`turnWith`), never faster than the filmed triple (2.95 somersaults a second). In a tuck or a pike he turns as quickly in the last salto as in one he goes on from. That is real for the shape but not for the momentum, which can't change in the air: it is the help that makes a key do something. Gone into late, or again, the straight shape brings as much more as the time lost takes: the moment to let go stays about the same.
  - *Let go:* he opens and stays open (`openPose`), and slows down more than by the shape alone (`momentumOut`, for a single `killTo`). `findKickOut()` works out, for ten moments ahead, how far round he would land; from that come the best moments for one, two and three somersaults. A shape again takes the decision back (`takeBack`), a forced handspring as well.
  - *What he gets (`outcome`):* clean from 0.07 s before the best moment to 0.09 s after it, a little over-rotated when late. Within 0.2 rad of where he should come down it is clean as well, whatever the time says. Otherwise short or over, as long as he can land that by turning at most 3 rad/s faster or 5 slower than he would by himself; what is beyond that is a fall. Half-way between two of them he falls for 0.05 to 0.1 s of letting go, more with little height. Never letting go of a shape is never clean.
  - *Several keys let go together:* fingers never come up at once. Keys that come up within 0.08 s of each other are one kick-out: out of straight + twist he does all the twists he was going to do, and a pike whose keys come up one after the other is still let go of as a pike, not as a tuck. Shift let go on its own before that is his choice: he only finishes the twist he is in.
  - *Takeoff (`takeoffAt`):* the speed he comes in with decides how much there is to turn into height, the moment Space is pressed what he makes of it. The game sends that moment as `beat` (s from the touchdown, negative before it); 0.03 s before is best, 0.10 before to 0.02 after as good as that. Pressed later he is over his feet already: up to 38 degrees flat instead of 22, low and long (after five whips 2.7 m high instead of 3.4). Pressed earlier he goes up steeply, higher and only half as far, with up to a third less rotation in any shape: a double straight no longer comes round, tucked in on the way it still does. `SkillReport::beat` says how far off it was. Up held at the touchdown, or pressed within 0.08 s of it, takes off as the filmed double layout: leaning back over the feet with the hips in front.
  - *Height:* 1.04 s in the air out of the round-off, 1.21 after three whips and 1.36 after six, in the last salto before the mat (`vzMore`) 0.07 to 0.1 s more, up to 3.6 m high. Straight out of another salto he has only what the landing gives back: lower than the first one, enough for a double, not for a triple.
  - *Best moments (s after the takeoff):* double straight 0.87 at every speed and timing, held from the takeoff or pressed up to 0.2 s after it. Double tuck and double pike let go between 0.68 and 0.72 are clean at every speed. Full-full 0.80. Triple 1.05 to 1.12.
  - *Height decides how many:* two somersaults go from the round-off on, three with 1.3 s in the air: as the last one from four whips on, in mid-track after six. High enough for it he pulls the tuck tighter from 0.45 s on, as in the filmed triple (`pull`). Too weak for a double straight he can still tuck it in half-way.
  - *Pike:* the longer he holds it the further he folds in, as far as `closedPike`: the back a little round, the chest a hand's width and the head a forearm's length from the legs. He turns about as fast as in the tuck.
  - *Twist (`planTwist`):* as long as the twist key is down he twists for as many whole turns as he can finish at the pace of the shape he is in; let go, he finishes the one he is in. In the straight shape and in the tuck that is about one turn per somersault; pressed up to 0.2 s late he twists a little faster and still makes two (`twistHurry`). In no shape he goes on straight with the arms in, twists nearly twice as fast (up to four turns, `twistFast`) and the somersault slows down (`spinKeep`). A tap is one turn, in a single onto the mat a half as long as no shape is held (going into one makes a whole turn of it). He can't twist in a pike: he snaps out straight for it and folds again when the twist is done (`wanted`). The body leans to the side as far as the momentum asks for.
  - *So by fingers:* twist alone = two twists out of the round-off, three from two or three whips on, four from four (four on the mat from two). Straight + twist = full-full. Let go of the straight shape on the way and keep the twist = Miller (0.5 to 0.6 s after four whips, 0.5 to 0.7 after five and more); on the mat a Killer, four twists in a double straight (0.38 to 0.48 s after five whips, to 0.54 after more), or let go of it early and press it again for 0.15 to 0.3 s; earlier than that four twists in a single.
  - *Levels (`byLevel`):* `level` in an element's parameters is 0 (easy), 1 (medium) or 2 (hard, also when the game says nothing). Easier means that a mistimed Space counts less (a third, two thirds), a wider window for the kick-out (0.14 s early to 0.16 late, 0.10 to 0.12), 6 or 3 % more takeoff speed up to the same top, and speed gathered in fewer whips.
  - *What it counts as:* the easiest shape he was in for 0.15 s or more; two keys never come up together.
- **When he lands (`timeToLanding`):** what a press is timed against. It is right to 0.005 s from the takeoff on (0.03 s out of a slow handspring), and in a handspring or round-off it counts over the hands to the feet.
- **Missed exits:** coming short out of a double in mid-track he goes on into a high, wobbly whip. Over-rotated he has to do a back handspring; `forcedHandspring()` says so from the double's takeoff, and `setElement()` takes nothing else there but the landing, so a pick is for the element after it.
- **A pass that ends without a salto (`rebound_`):** out of a whip or a handspring he can't stand still on the mat from 5 to 7 m/s. He blocks as for a salto, jumps straight up and lands that on two feet (`clips/whip__landing.clip`, one contact with a jump in it, found by `reboundIn`). The faster he comes in, the higher and further he jumps (`reboundWay`); after a whip that went wrong he goes less high and takes a step. Drawn from key poses, not traced.
- **Back handspring:** it keeps 0.91 of his speed over the hands into a whip and 0.74 into a salto, where he blocks with the feet far in front (traced). A salto picked too late for that starts from the higher speed but goes no higher (`handsKeep_`). The big skills have rows of their own for it (`back_handspring__*` in `tuned_params.inc`).
- **Hold to twist (`holdTwist`):** for elements picked by name, not for `Salto`. `TwistHold` starts the twist and it goes on until `TwistRelease`; then the arms open and he ends on the next number of twists he can stop for. Half turns in single straight saltos (a half ends the pass), whole ones in doubles, straight (full-in, full-out, full-full, Miller) and tucked. Never fewer than were picked at the takeoff. Pressed in the second somersault it is a full-out; pressed too late it does nothing.
- **Tests:** `tests/test_play.cpp` plays passes the way a player does; `tests/test_fly.cpp` the saltos decided in the air: what each sequence of keys becomes, what `air()` says beforehand, and 240 passes of keys pressed at random.

## Known limitations

1. **Takeoffs of the simulated technique are about 8% short of the best measured values.** Layout takeoff is 4.69 m/s vertical against 5.06 m/s measured, and peak track force is about 5 kN against 6.9–8.4 kN. This matches Yeadon & King's own torque-driven model of the same layout, which also got 4.69 m/s. Contact time matches (0.13 s against 0.12 s).
2. **Contacts are played, not simulated.** The joint loads and ground forces of a played contact are not limited by strength.
3. **Some help in the air.** The spin may change by up to 1.5 rad/s when another element is picked in flight, and up to 2.7 rad/s when a twist is. A salto decided in the air gets its momentum from the shape that is held (see above).
4. **No video example** for the full-ins and full-outs, the tucked full-full, and the falls: those clips were made by hand.
5. **Guessed values** are marked `[GUESS]` in the code. The main ones are segment widths, hand and sole stiffness, strength limits, round-off entry, and the back-tuck takeoff target.
6. **Male athlete only.** de Leva's female table is in the research data and isn't wired in yet.

## Layout

```
include/tumble/   math, body, motor, sim, loads, skills, clip, motion, io headers
src/              implementation (+ tuned_params.inc generated by tools/apply_tuned.py,
                  round_off_motion.inc generated by tools/clip2inc.py)
apps/             tumble_cli (run a pass), tune (technique optimiser), validate
tests/            physics unit tests, free play, passes played as a player does (ctest)
clips/            the movements, one text file per skill and per join
tools/            render.py, make_viewer.py + viewer_template.html, tune_all.sh, apply_tuned.py,
                  clip2inc.py, clips2inc.py
```
