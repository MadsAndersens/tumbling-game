# Personal whip styles in the game

The player shapes their own whip in the pose tool, gives it a name and a height, and saves it as a file. The game reads
that file and uses it for the whips. No engine change is needed: poses go through `PassController::setClip`, height through
the whip's `guideVz`.

| File | What it is |
| --- | --- |
| `whip_style.hpp` | the loader, header only, namespace `tumble_style`: include it in the game |
| `try_style.cpp` | runs three passes with each style file and prints whether he lands, how high the whips go, how fast the joints move |
| `../tools/make_styles.mjs` | writes eight test styles and checks the tool's side of the rules below |

## In the game

```cpp
#include "whip_style.hpp"
tumble_style::WhipStyle style; std::string why;
if (tumble_style::WhipStyle::load(path, style, &why))
    tumble_style::use(&style, clips);          // clips: the engine's built-in clips by key (default_clips.inc)
// nullptr puts the standard whip back. Call it between passes, never during one.

// The height, for EVERY whip the game sets, the automatic weak ones too:
params[key] = style.takeoffVz(standardVz);     // key: "kin.guideVz" if the whip's row has it, else "guideVz"
```

`builtIn()` and `run()` in `try_style.cpp` show both in full. `setElement` cuts the pass after the element it sets, so
give the height in the same call that sets the whip.

## File

Plain text. The pose tool saves it as `<name>.whip.txt` (its download list has no other text ending). The loader doesn't
care about the file name.

```
tumble-style/1 whip
name My whip
height 0.05                 metres above (+) or below (-) the standard whip's top
phase feet 33               33 lines: change of the hips (x y z, m), turn of the pelvis (rotation vector, world axes, rad),
...                         then 16 segments x (flex, abd, rot), rad; spread evenly over the phase
phase air 33
...
edit {...}                  for the pose tool only, brings the style back in for more changes
```

All numbers are changes to the standard whip, so a style keeps working when the standard whip clip is improved.
Between a styled whip and another skill the change grows over the feet contact, or fades out over the second half of the
flight, so the other skill's own poses stay as they are. A skill that comes down into a styled whip ends in its first pose.

## Limits, measured in the engine (37e2626)

- Height: -3 cm to +22 cm. Asked and measured tops agree within 1 cm. Below -3 cm the engine lifts the whip again to get
  him round (at -5 cm the top is only 2 cm lower), so the loader and the tool stop there.
- All eight test styles land in all three passes, with no joint faster than in the standard passes.
- Lower hips, leaning back at takeoff, arms and legs come through as posed. Hips moved ALONG the track during the contact do not:
  the engine moves the body over the feet on its own speed curve and picks the pose that belongs to each place.
