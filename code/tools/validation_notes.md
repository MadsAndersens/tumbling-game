## How to read this

**The game does not play the saltos measured here.** They are the older simulated technique (`PassController` without a
clip). Since late December 2026 the game plays every salto from a clip, and the engine and
`src/tuned_params.inc` were changed for that. The simulated technique was not tuned again, so most rows below the unit tests
fail now; on 22 December, before that change, 19 of 30 were within tolerance. How the played saltos compare with film is in
[README.md](README.md#how-a-pass-is-played), and `tests/test_fly.cpp` and `tests/test_play.cpp` check them.

- **Unit tests** check the mechanics itself against exact results: conservation laws, the ballistic parabola, the inertia ratio and static equilibrium. They should all pass to the stated tolerance. A failure means a bug, not a modelling choice.
- **Skill comparisons** start each salto from the touchdown velocities measured by Yeadon & King (2002), 4.46 m/s forward and 0.67 m/s down for the layout, and 4.83 / 0.27 m/s for the double. The run uses the skill's tuned default technique. The body orientation and rotation at touchdown weren't available, so they are technique parameters (`startLean`, `startOmega`).
- Rows marked **tuned = yes** were targets of the technique optimiser (`tools/tune_all.sh`). Agreement there shows the model *can* reproduce the measurement with a human-strength technique. It is not an independent prediction. Rows marked **no** were never optimised: peak ground force for the layout, peak height and landing speed of the double back, the tilt needed for twisting, and joint loads.
- **Strength ratio** is the worst peak joint moment divided by a guessed strength limit. Values up to about 1.4 are plausible for eccentric (braking) actions, and values above that mean the technique asks for more than a human can give.

## Sources

- de Leva P. (1996) Adjustments to Zatsiorsky–Seluyanov's segment inertia parameters. *J Biomech* 29:1223–1230. Data from the BMClab `BSPmale_ZdeLeva.txt` file.
- Yeadon M.R., King M.A. (2002) Evaluation of a torque-driven simulation model of tumbling. *J Appl Biomech* 18:195–206. Track spring constants, touchdown and takeoff velocities, angular momentum and contact times, as collected for this project.
- Geiblinger H., Morrison W.E., McLaughlin P.A. Double back somersault takeoff and landing (World Championships, men). Takeoff vertical velocity, contact time, peak COM height and landing speed, as collected for this project.
- Mkaouer B. et al. (2013) Kinematic and kinetic analysis of the back salto from different acrobatic series. Peak vertical ground reaction force of 6874–8423 N.
- Yeadon M.R. (1993) The biomechanics of twisting somersaults, parts I–IV. *J Sports Sci*. The aerial twisting mechanism.
- King M.A., Yeadon M.R. (2004) Maximising somersault rotation in tumbling. *J Biomech*. Maximum approach speed of about 7 m/s.

## Known deviations and why

- **Contact times are about 10–25% shorter than measured.** The legs are rigid at their prescribed angles, while real legs and tendons stretch. Yeadon & King's model included an ankle series elastic element for this. The tuner trades contact time against takeoff velocity.
- **Hand contact, sole stiffness, landing mat and strength limits are guesses.** The results most sensitive to them are the round-off and handspring timings and the strength ratios.
- **The round-off's half turn** comes partly from a friction-limited twisting torque at the hands. That approximates the real hand-placement mechanics, which the point-contact hands can't represent.
