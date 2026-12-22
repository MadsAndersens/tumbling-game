## Skill-level comparison with published data

Each skill starts from a measured touchdown state (Yeadon & King 2002) and runs with its default (tuned) technique.
'Tuned' rows were optimisation targets, so agreement there shows the model *can* reproduce the data; the other rows are independent checks.

| skill | quantity | simulated | published | tolerance | result | tuned? | source |
|---|---|---|---|---|---|---|---|
| back_layout | takeoff vertical velocity (m/s) | 4.69 | 5.06 | ±0.3 | **FAIL** | yes | Yeadon & King 2002 |
| back_layout | takeoff vertical velocity vs Y&K's own torque-driven model (m/s) | 4.69 | 4.69 | ±0.15 | pass | no | Yeadon & King 2002, matching simulation |
| back_layout | takeoff horizontal velocity (m/s) | 2.94 | 2.75 | ±0.4 | pass | yes | Yeadon & King 2002 |
| back_layout | takeoff angular momentum (kg m^2/s) | 59.8 | 56 | ±6 | pass | yes | Yeadon & King 2002 |
| back_layout | contact time (s) | 0.129 | 0.12 | ±0.02 | pass | yes | Yeadon & King 2002 |
| back_layout | peak vertical GRF (N), range 6874-8423 | 5.01e+03 | 7.65e+03 | ±775 | **FAIL** | no | Mkaouer 2013 |
| back_layout | somersault in flight (rev), lands upright | 0.863 | 1 | ±0.1 | **FAIL** | no | definition |
| back_layout | lands on the mat (autopilot spotting), 1 = yes | 1 | 1 | ±0.5 | pass | no | simulation outcome |
| back_layout | joint strength ratio | 0.846 | 0.7 | ±0.7 | pass | no | limits (guess); <= 1.4 allows eccentric |
| double_back_tuck | takeoff vertical velocity (m/s) | 3.97 | 4.2 | ±0.25 | pass | yes | Geiblinger et al. 1995 (Worlds, men) |
| double_back_tuck | takeoff horizontal velocity (m/s) | 2.66 | 3.21 | ±0.4 | **FAIL** | yes | Geiblinger et al. 1995 (Worlds, men) |
| double_back_tuck | contact time (s) | 0.131 | 0.13 | ±0.02 | pass | yes | Geiblinger et al. 1995 (Worlds, men) |
| double_back_tuck | peak vertical GRF (N), range 6874-8423 | 6.65e+03 | 7.65e+03 | ±775 | **FAIL** | yes | Mkaouer 2013 |
| double_back_tuck | peak COM height (m) | 1.87 | 2.16 | ±0.15 | **FAIL** | no | Geiblinger et al. 1995 (Worlds, men) |
| double_back_tuck | vertical landing speed (m/s) | 4.45 | 4.97 | ±0.32 | **FAIL** | no | Geiblinger et al. 1995 (Worlds, men) |
| double_back_tuck | somersault in flight (rev) | 1.93 | 2 | ±0.15 | pass | no | definition |
| double_back_tuck | lands on the mat (autopilot spotting), 1 = yes | 1 | 1 | ±0.5 | pass | no | simulation outcome |
| double_back_tuck | joint strength ratio | 1 | 0.7 | ±0.7 | pass | no | limits (guess); <= 1.4 allows eccentric |
| full_twist | twists in flight (rev) | 0.937 | 1 | ±0.08 | pass | yes | definition |
| full_twist | peak tilt angle (deg) | 15.3 | 6.2 | ±4 | **FAIL** | no | research ref. estimate |
| full_twist | lands on the mat (autopilot spotting), 1 = yes | 0 | 1 | ±0.5 | **FAIL** | no | simulation outcome |
| full_twist | joint strength ratio | 0.855 | 0.7 | ±0.7 | pass | no | limits (guess); <= 1.4 allows eccentric |
| double_full | twists in flight (rev) | 2.04 | 2 | ±0.1 | pass | yes | definition |
| double_full | peak tilt angle (deg) | 21.5 | 12.4 | ±5 | **FAIL** | no | research ref. estimate |
| double_full | lands on the mat (autopilot spotting), 1 = yes | 0 | 1 | ±0.5 | **FAIL** | no | simulation outcome |
| double_full | joint strength ratio | 1.32 | 0.7 | ±0.7 | pass | no | limits (guess); <= 1.4 allows eccentric |
| back_tuck | takeoff vertical velocity (m/s) | 3.83 | 3.6 | ±0.5 | pass | yes | research ref. estimate (guess) |
| back_tuck | lands on the mat (autopilot spotting), 1 = yes | 1 | 1 | ±0.5 | pass | no | simulation outcome |
| back_tuck | somersault in flight (rev) | 0.952 | 1 | ±0.12 | pass | no | definition |
| back_tuck | joint strength ratio | 0.987 | 0.7 | ±0.7 | pass | no | limits (guess); <= 1.4 allows eccentric |

19/30 within tolerance; independent checks: 11/19.

## Passes (autopilot)

| pass | result | landing |
|---|---|---|
| round_off, back_handspring, back_layout | completed (3/3 elements) | stuck (COM -0.01 m from feet centre) |
| round_off, back_handspring, back_tuck | completed (3/3 elements) | stuck (COM -0.00 m from feet centre) |
| round_off, back_handspring, full_twist | completed (3/3 elements) | stuck (COM -0.01 m from feet centre) |
| round_off, back_handspring, double_full | completed (3/3 elements) | stuck (COM -0.04 m from feet centre) |
| round_off, back_handspring, double_back_tuck | completed (3/3 elements) | stuck (COM -0.01 m from feet centre) |
| round_off, back_handspring, whip, back_layout | failed in element 5 (landing): hands touched the landing mat | - |
| round_off, back_handspring, back_handspring, back_handspring, whip, back_handspring, back_handspring, double_back_tuck | failed in element 3 (back_handspring): landed on feet without hand support | - |
| round_off, back_handspring, whip, whip, whip, back_handspring, back_handspring, back_layout | failed in element 6 (back_handspring): fell on the seat/back | - |
