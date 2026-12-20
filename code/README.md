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
| Dynamics (`sim.cpp`) | Hybrid 3D multibody model (Kane's method). Hip, knee and ankle flexion are torque-driven forward dynamics; shoulder flexion is torque-driven too while the hands are on the floor. All other joints follow the motor program (Yeadon-style angle driving). Root translation and rotation are free. Integrated with RK4 at 0.4 ms (the same step the tuner uses). | Exact rigid-body mechanics. |
| Muscles (`torques.cpp`) | Each torque-driven joint has flexor and extensor torque generators. Activation tracks the motor-program target (PD law), limited by a Hill torque–velocity curve (concentric) and 1.4× isometric (eccentric), plus passive range-of-motion stops. The ankle has a series elastic element: the joint torque is carried by a tendon spring in series with the contractile element. | Ankle series stiffness 465 N·m/rad from Yeadon & King (2002). Isometric strengths and the Hill curve shape are guesses of the same order as Wilson, King & Yeadon (2006). |
| Motor program (`motor.cpp`) | Each joint degree of freedom moves along C1-continuous cubic transitions toward targets set by the skill technique or the player. A new target starts from the current angle and rate. Joint speed is capped at 18 rad/s. | Speed cap is a guess. |
| Track (`sim.cpp`) | Foot contact points (heel, ball and toe) press through stiff sole springs onto one lumped track spring, solved as a conservative series-spring system. Friction is a tangential spring limited to μ = 1. The last element lands on a soft, damped landing mat. | Track springs: Yeadon & King (2002), 75,528 N/m vertical and 57,052 N/m horizontal. Sole, hand and mat springs are guesses. |
| Strength check (`loads.cpp`) | Inverse dynamics gives the net moment at every joint from the motion and ground forces (15 ms low-pass). Peak moment divided by a strength limit flags superhuman technique, and the tuner penalises it. | Strength limits are order-of-magnitude guesses. |
| Skills (`skills.cpp`) | Each skill is a technique that reacts to touchdown, takeoff, hand contact and progress through the flight. The player issues `Tuck`, `Open` and `Twist` inputs, and the autopilot issues the same inputs at good times. | Technique values are tuned (`tools/tune_all.sh`, `src/tuned_params.inc`). |
| Twisting | One arm comes down before the other, plus a little lateral bending, which tilts the body out of the somersault plane (Yeadon 1993). A small friction-limited twisting torque from the feet at takeoff adds contact twist. The arms fold in front of the chest (forearms crossed) to speed the twist and open sideways to stop it. | Physics plus the tuned timing. |
| Tuck | Hips about 130°, knees 140°, hands grabbing the shins. | Joint angles are guesses; the arm angles come from a grid search that puts the hands on the shins. |

## What is validated

See [VALIDATION.md](VALIDATION.md). In short:

- **Unit tests (`tests/test_physics.cpp`):** angular and linear momentum are conserved in flight to machine precision with arbitrary 3D joint motion, and the COM follows the exact parabola. Energy is conserved for a torque-free rigid body, and the series-spring track conserves energy when undamped. Tucking speeds up rotation by exactly the inertia ratio. Standing ground reaction equals body weight. Inverse-dynamics shoulder moment matches the static hand calculation, and the motor program is C1-continuous and respects its speed cap. The whole-body moments of inertia match the research reference (de Leva based) within 15%.
- **Published data:** layout and double back takeoffs start from the touchdown states measured by Yeadon & King (2002), and their takeoff velocity, angular momentum, contact time and peak force are compared with Yeadon & King (2002), Geiblinger et al. and Mkaouer et al. (2013).

## Known limitations

1. **Takeoffs are about 8% short of the best measured values.** Layout takeoff is 4.7 m/s vertical against 5.06 m/s measured, and peak track force is about 5 kN against 6.9–8.4 kN. Contact time now matches (0.13 s against 0.12 s). Twisting saltos reach their twist count but land about 0.1 rev short of upright. Likely causes are the guessed strengths and the missing series elasticity at the knee and hip.
2. **The round-off starts with the hands on the floor.** The run-up, hurdle and lunge aren't simulated, because a rigid lunge leg vaulted the body. The entry state (speed, angle, rotation and partial half turn) is a set of technique parameters. The rest of the half turn comes from a friction-limited twisting torque at the hands, which approximates real hand placement.
3. **Chained passes still fail.** The round-off now loads the hands (0.145 s support, torque-driven shoulders), but the following back handspring does not yet set up the next salto. Technique can be tuned per transition (`<previous>__<skill>` entries in `tuned_params.inc`, e.g. `round_off__back_handspring`), but the solutions found so far are sensitive to small changes, even to the time step. Robust chaining needs an autopilot that adapts each takeoff to the touchdown state it gets. See the pass table in VALIDATION.md.
4. **Landings on the mat fail.** With compliant legs, a salto that arrives a little under- or over-rotated with 3 m/s of backward speed tips over the feet instead of sticking (the old rigid legs hid this). The autopilot opens for landing when the floor is 0.12 s away, but it does not yet correct rotation or lean back into the landing. The mat stiffness and damping are guesses.
5. **Guessed values** are marked `[GUESS]` in the code. The main ones are segment widths, hand and sole stiffness, strength limits, round-off entry, and the back-tuck takeoff target.
6. **Male athlete only.** de Leva's female table is in the research data and isn't wired in yet.
7. **No game front end yet.** `PassController::input()` and `autopilot = false` are the hooks for real-time play. The HTML viewer replays simulated passes.

## Layout

```
include/tumble/   math, body, motor, sim, loads, skills, io headers
src/              implementation (+ tuned_params.inc generated by tools/apply_tuned.py)
apps/             tumble_cli (run a pass), tune (technique optimiser), validate
tests/            physics unit tests (ctest)
tools/            render.py, make_viewer.py + viewer_template.html, tune_all.sh, apply_tuned.py
```
