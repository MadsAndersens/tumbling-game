# Where things come from

The [GPL, version 3](LICENSE) covers this project's own code and the files made by
its own scripts. The parts below come from elsewhere.

**Is something of yours in here against your will?** If I used your video, files or anything else by
accident, contact me, Mads, and I will remove it immediately:
[open an issue](https://github.com/MadsAndersens/tumbling-game/issues/new) or reach me through
[my GitHub profile](https://github.com/MadsAndersens).

| What | Where | Origin | Terms |
|---|---|---|---|
| Gymnast bodies, heads, hair and textures | `figure/assets/rocketbox/`, `figure/out/` | Microsoft Rocketbox avatars, refitted and re-dressed; [which ones](figure/assets/rocketbox/README.md) | MIT, [license](figure/assets/rocketbox/LICENSE.md) |
| Coaches, judges, spectators | `figure/out/props/` | Microsoft Rocketbox avatars | MIT, same file |
| Older body mesh | `figure/assets/makehuman/` | MakeHuman | CC0, [details](figure/assets/makehuman/README.md) |
| Barlow fonts | `game/fonts/` | The Barlow Project Authors | SIL Open Font License 1.1, [license](game/fonts/OFL.txt) |
| glad, cgltf, stb, miniaudio, Monocypher 4.0.3 | `game/third_party/` | Their authors | Permissive; the terms are in each file |
| GLFW | downloaded when building | glfw.org | zlib/libpng |
| Hall textures, boards, scoreboards | `game/assets/hall/` | Drawn by `game/tools/make_*_textures.py`; events and sponsors are invented | GPL-3.0, this project |
| Impact sounds of the track and the mat | `game/sounds/` (`step`, `hand`, `feet`, `big`, `mat`) | Cut from a 2025 World Championships broadcast by `game/tools/cut_hits.py` | **Not ours and not covered by the GPL.** Do not reuse them. They are in the downloads too; see below |
| Impact sounds of the air track | `game/sounds/air*.wav` | Three recordings of an inflatable mattress by j1987 on Freesound: [532127](https://freesound.org/s/532127/), [532130](https://freesound.org/s/532130/), [532134](https://freesound.org/s/532134/); cut and layered by `game/tools/cut_air_hits.py` | CC0 |
| Body and tumbling measurements | `code/`, `tumbling_reference_data.json` | Published papers, cited where they are used | Facts and figures, cited |
| Skill clips before they become the engine's tables | `clips/` | Made by the scripts in `anim/` from the measurements in `anim/data/`, some parts by hand; [which script makes which clip](anim/README.md) | See [Movement data](#movement-data) |
| Joint positions, 3D poses and camera motion measured in the source videos | `anim/data/` | Measured from video of real tumblers by the scripts in `anim/scripts/`, which run the pose models RTMPose-x and SAM 3D Body; [which video each file is from](anim/README.md). No video and neither model is in the repository | See [Movement data](#movement-data) |

## Movement data

The movement is animated after videos found on YouTube.

`code/clips/*.clip` and the tables `code/src/default_clips.inc`,
`code/src/round_off_motion.inc`, `game/src/run_up_motion.inc` and
`game/src/run_stride_motion.inc` hold joint angles over time, and so do the key poses in `code/src/front.cpp`. Many were traced
from video of real tumblers and then adjusted; others were made by hand. They
contain no picture or sound from the videos and name no athlete.

| Source | Movements |
|---|---|
| Broadcast of the 2026 World Championships, men's final | run-up, round-off, back handspring, whips, double back tuck, double layout, full-full (straight), Miller, triple back tuck, the last landing |
| Three side-on videos from the Danish gymnastics community | back tuck, back pike and layout in the air, half, full, 1 1/2 and double full twist |
| Broadcast of the Face Off League final 2025 | the takeoff backwards off a double mini; by eye: the hands behind the knees in a full-in triffis, the run-up to a trampoline, sizes and landings of the setups |
| Side-on videos of mini-tramp jumps | the jump onto a mini-tramp and the takeoff from it; by eye: the half twists in freestyle |
| Made by hand, without a video of the skill | full-in and full-out, tucked full-full, the exits that come up short or turn too far, the falls |

The joins between skills are blended from these. Timing and arm positions were also compared
with a broadcast of the 2025 World Championships, men's team final.

`clips/*.json` hold the same movements one step earlier, one file per skill, and
`anim/data/` holds what was measured in the videos to make them: where the joints are
in each frame, in pixels, 3D poses estimated from single frames, and how the camera
moved. These files too contain no picture or sound from the videos and name no athlete.

## Impact sounds

The recordings in `game/sounds/`, except the air track's (`air*.wav`, CC0), belong to whoever holds the rights to the broadcast, and nobody has
given permission. They are used here in a free game that makes no money. If you hold rights in them and
object, contact me as above and they will be removed; without the files the game makes its own sounds.

They are meant to be replaced by recordings of our own: [how to send some](CONTRIBUTING.md#record-track-sounds).

## Adding something

Only add files that you made yourself, whose license allows redistribution in a
GPL-3.0 project, or that you have cleared with the owner:
[what that means](CONTRIBUTING.md#what-you-may-add). Add a row here in the same pull request, with the
origin and the terms, and for cleared files who gave permission and for what.
