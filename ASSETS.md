# Where things come from

The [GPL, version 3](LICENSE) covers this project's own code and the files made by
its own scripts. The parts below come from elsewhere.

| What | Where | Origin | Terms |
|---|---|---|---|
| Gymnast bodies, heads, hair and textures | `figure/assets/rocketbox/`, `figure/out/` | Microsoft Rocketbox avatars, refitted and re-dressed; [which ones](figure/assets/rocketbox/README.md) | MIT, [license](figure/assets/rocketbox/LICENSE.md) |
| Coaches, judges, spectators | `figure/out/props/` | Microsoft Rocketbox avatars | MIT, same file |
| Older body mesh | `figure/assets/makehuman/` | MakeHuman | CC0, [details](figure/assets/makehuman/README.md) |
| Barlow fonts | `game/fonts/` | The Barlow Project Authors | SIL Open Font License 1.1, [license](game/fonts/OFL.txt) |
| glad, cgltf, stb, miniaudio | `game/third_party/` | Their authors | Permissive; the terms are in each file |
| GLFW | downloaded when building | glfw.org | zlib/libpng |
| Hall textures, boards, scoreboards | `game/assets/hall/` | Drawn by `game/tools/make_*_textures.py`; events and sponsors are invented | GPL-3.0, this project |
| Impact sounds | `game/sounds/` | Cut from a 2025 World Championships broadcast by `game/tools/cut_hits.py` | **Not ours and not covered by the GPL.** Do not reuse them. The downloads leave them out, and the game then makes its own sounds |
| Body and tumbling measurements | `code/`, `tumbling_reference_data.json` | Published papers, cited where they are used | Facts and figures, cited |
| Skill clips before they become the engine's tables | `clips/` | Made by the scripts in `anim/` from the measurements in `anim/data/`, some parts by hand; [which script makes which clip](anim/README.md) | See [Movement data](#movement-data) |
| Joint positions, 3D poses and camera motion measured in the source videos | `anim/data/` | Measured from video of real tumblers by the scripts in `anim/scripts/`, which run the pose models RTMPose-x and SAM 3D Body; [which video each file is from](anim/README.md). No video and neither model is in the repository | See [Movement data](#movement-data) |

## Movement data

`code/clips/*.clip` and the tables `code/src/default_clips.inc`,
`code/src/round_off_motion.inc`, `game/src/run_up_motion.inc` and
`game/src/run_stride_motion.inc` hold joint angles over time. Many were traced
from video of real tumblers, including a World Championships broadcast, and
then adjusted; others were made by hand. `clips/*.json` hold the same movements
one step earlier, one file per skill, and `anim/data/` holds what was measured in
the videos to make them: where the joints are in each frame, in pixels, 3D poses
estimated from single frames, and how the camera moved. None of these files
contains a picture or sound from the videos or names an athlete.

**The rights to the source videos have not been cleared**, and the project's
license cannot grant rights this project does not hold. Check this yourself before you
use the movement data commercially. If you hold rights in a source and object,
open an issue and the data concerned will be looked at.

## Adding something

Only add files that you made yourself or whose license allows redistribution in a
GPL-3.0 project. Add a row here in the same pull request, with the origin
and the terms. Never add video, pictures or sound from broadcasts, or anything
else you only have for private use.
