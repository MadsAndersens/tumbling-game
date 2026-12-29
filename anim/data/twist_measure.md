# Straight saltos with 0 to 2 twists: measured timing

Source: Mads's side-view videos (25 fps). Twists: "Rondat-flik-strakt m. 1/2, 1/1, 1 1/2, 2/1 skrue" (round-off, handspring, straight salto). Plain layout: "Rondat whip flikflak" + layout. Same athlete.
Method: 2D track (RTMPose) and 3D skeleton (SAM 3D Body) per frame; camera pan taken out by background matching; scale and timing checked by fitting free fall to the flight (the athlete's leg comes out 0.83 to 0.88 m in all five passes, so the video is real time). Takeoff and landing instants read from the frames, +-0.02 s. Twist = turn of hips and shoulders about the long axis, corrected for the camera angle, +-10 deg; checked against the instants where the shoulders are seen edge-on.

| salto | flight s | takeoff vz m/s | COM rise m | somersault deg/s (mean) | 0-0.2 s | 0.2-0.5 | 0.5-0.8 | 0.8-end | twist at takeoff deg | first arm leaves overhead s | twist done s after takeoff | before landing s | peak twist deg/s |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| plain layout | 1.12 | 5.5 | 1.53 | 298 | 313 | 308 | 317 | 261 | - | 0.11 | - | - | - |
| 1/2 twist | 1.11 | 5.4 | 1.46 | 323 | 340 | 302 | 373 | 283 | 5 | 0.16 | 0.83 | 0.29 | 307 |
| 1/1 twist | 1.11 | 5.1 | 1.32 | 317 | 297 | 321 | 358 | 285 | 32 | 0.13 | 0.96 | 0.15 | 642 |
| 1 1/2 twist | 1.12 | 5.4 | 1.47 | 311 | 318 | 303 | 384 | 246 | 40 | 0.14 | 1.05 | 0.07 | 693 |
| 2/1 twist | 1.08 | 5.2 | 1.36 | 303 | 293 | 279 | 356 | 280 | 52 | -0.01 | 1.08 | -0.00 | 1092 |

Horizontal speed in flight about 2.5 m/s (2.0 to 2.9 after correcting the camera angle). Landing on a soft mat at track height; the COM lands 0.05 to 0.15 m lower than it took off.

## Every 0.1 s after takeoff

Somersault = turn of the hip-to-shoulder line since takeoff (deg). Twist in deg. Arms = angle of each upper arm from straight overhead (0 = overhead, 90 = sideways or forward, 180 = down along the body); "first" is the arm that moves first.

**plain layout**

| t s | 0.0 | 0.1 | 0.2 | 0.3 | 0.4 | 0.5 | 0.6 | 0.7 | 0.8 | 0.9 | 1.0 | 1.1 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| somersault | 0 | 32 | 63 | 92 | 123 | 155 | 188 | 220 | 250 | 279 | 307 | 329 |
| first arm | 27 | 43 | 71 | 99 | 128 | 134 | 140 | 120 | 97 | 78 | 65 | 46 |
| second arm | 16 | 18 | 24 | 49 | 84 | 110 | 115 | 107 | 95 | 71 | 53 | 30 |

**1/2 twist**

| t s | 0.0 | 0.1 | 0.2 | 0.3 | 0.4 | 0.5 | 0.6 | 0.7 | 0.8 | 0.9 | 1.0 | 1.1 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| somersault | 0 | 37 | 68 | 95 | 125 | 159 | 192 | 232 | 271 | 301 | 329 | 357 |
| twist | 5 | 5 | 21 | 34 | 51 | 81 | 105 | 127 | 155 | 173 | 175 | 176 |
| first arm | 27 | 31 | 57 | 82 | 121 | 137 | 168 | 163 | 145 | 98 | 49 | 27 |
| second arm | 21 | 14 | 20 | 44 | 89 | 133 | 157 | 161 | 140 | 80 | 45 | 24 |

**1/1 twist**

| t s | 0.0 | 0.1 | 0.2 | 0.3 | 0.4 | 0.5 | 0.6 | 0.7 | 0.8 | 0.9 | 1.0 | 1.1 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| somersault | 0 | 35 | 59 | 83 | 118 | 156 | 196 | 230 | 263 | 294 | 324 | 350 |
| twist | 32 | 50 | 85 | 133 | 161 | 218 | 267 | 292 | 312 | 327 | 346 | 354 |
| first arm | 28 | 35 | 62 | 100 | 143 | 161 | 165 | 147 | 109 | 83 | 49 | 26 |
| second arm | 18 | 22 | 44 | 87 | 136 | 161 | 143 | 107 | 61 | 37 | 29 | 21 |

**1 1/2 twist**

| t s | 0.0 | 0.1 | 0.2 | 0.3 | 0.4 | 0.5 | 0.6 | 0.7 | 0.8 | 0.9 | 1.0 | 1.1 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| somersault | 0 | 35 | 64 | 87 | 117 | 155 | 193 | 235 | 270 | 293 | 321 | 345 |
| twist | 40 | 65 | 116 | 164 | 231 | 286 | 343 | 390 | 426 | 468 | 506 | 530 |
| first arm | 30 | 39 | 72 | 110 | 144 | 132 | 151 | 116 | 74 | 48 | 46 | 63 |
| second arm | 27 | 17 | 46 | 100 | 89 | 100 | 145 | 115 | 60 | 28 | 39 | 36 |

**2/1 twist**

| t s | 0.0 | 0.1 | 0.2 | 0.3 | 0.4 | 0.5 | 0.6 | 0.7 | 0.8 | 0.9 | 1.0 | 1.1 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| somersault | 0 | 31 | 59 | 92 | 116 | 142 | 184 | 220 | 249 | 286 | 310 | 332 |
| twist | 52 | 104 | 157 | 235 | 331 | 441 | 513 | 572 | 624 | 660 | 688 | 703 |
| first arm | 46 | 104 | 116 | 140 | 156 | 163 | 116 | 112 | 154 | 141 | 86 | 48 |
| second arm | 26 | 38 | 96 | 67 | 100 | 140 | 82 | 41 | 24 | 37 | 32 | 34 |

## Reading

- All five saltos, the plain layout included, fly 1.08 to 1.12 s and somersault at about 300 to 320 deg/s on average. He does not turn slower in the twists than in the plain layout: every single straight salto is set as high as a double.
- Engine d06c8c6 for comparison (round_off back_handspring X): layout 0.78 s, vz 3.4, 418 deg/s; full twist 0.87 s, vz 4.0, 350 deg/s; double full 0.85 to 0.92 s, vz 4.0 to 4.4, 375 to 400 deg/s.
- Set-up before the turn: 1/2 twist: no turn at takeoff, arms overhead for 0.16 s, 15 deg after 0.2 s, slow turn (250 to 300 deg/s), finished 0.25 s before landing. 1/1: about 30 deg turned at takeoff, arms overhead for 0.13 s, 90 deg at 0.2 s. 1 1/2 and 2/1: 40 to 50 deg turned at takeoff (the turn starts while the feet are still on the track) and the arms come in right after takeoff.
- Within the flight the somersault is slowest in the first 0.5 s (arms up or coming down), fastest from 0.5 to 0.8 s (arms in), and slows again in the last 0.3 s when the arms open for the landing.
