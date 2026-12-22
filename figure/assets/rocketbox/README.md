# Microsoft Rocketbox avatar (body of the gymnast figure)

`sports_male_01.glb` is `Assets/Avatars/Professions/Sports_Male_01/Export/Sports_Male_01.fbx` from
https://github.com/microsoft/Microsoft-Rocketbox, converted to glb with assimp (`assimp export`).
`sports_male_01/*.png` are that avatar's `m021_{body,head}_{color,normal,specular}.tga` textures
saved as PNG; `preview.png` is the repository's preview image.

Licence: MIT, Copyright (c) 2020 Microsoft (checked in the source repository's LICENSE.md,
copied here as LICENSE.md). MIT allows use in a game and redistribution in this repository as
long as the copyright and licence notice are kept with it.

How it is used: tools/fit_rocketbox.py places the avatar on the physics segments (segment
lengths and joint centres come from the physics skeleton), keeps its artist skin weights
(summed per physics segment) and its photo textures (packed into one 4096x2048 atlas: body
left, head right). The singlet and shorts are made over it by tools/make_figure.py.

`sports_male_04.glb` + `sports_male_04/` (texture tag m026) are the same repository's
Sports_Male_04 (tank top, shorts, trainers), same licence, kept as an alternative:
`FIG_RB_MODEL=sports_male_04 FIG_RB_KIT=0 python3 tools/make_figure.py ...` builds it in its own
clothes. `FIG_RB_KIT=0` alone builds Sports_Male_01 in his own trunks.
