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

## People of the hall (`figure/out/props/people.bin`)

45 avatars and motion clips of the same library, made into one file by
`tools/hall_people.py` (the avatars used are listed in `tools/hall_people.txt`). They were taken from
the GLB conversions on Hugging Face (`engine/` files), both marked MIT with the notice
"Microsoft Rocketbox Avatar Library, Copyright (c) 2020 Microsoft, MIT License":

- https://huggingface.co/datasets/codepawl/rocketbox-avatars-glb
- https://huggingface.co/datasets/codepawl/rocketbox-motions-glb

Changes: simplified to two levels of detail, 32 bones, smaller textures, a clothing mask added, clips
cut into loops and resampled; folded arms, hands on hips and raised arms are our own.

## The player's own tumbler (`figure/out/looks/`)

`sports_female_01.glb` + `sports_female_01/` (the woman's body) and the twelve heads in
`figure/out/looks/*.glb` come from the same Hugging Face conversion,
https://huggingface.co/datasets/codepawl/rocketbox-avatars-glb (MIT, notice as above). Which avatar each
head is from is listed in `tools/make_looks.sh`, which makes the whole folder again.

Changes: `tools/rocketbox_hf.py` turns a file into the layout of this folder; `tools/make_figure.py`
fits the woman to the physics segments; `tools/make_heads.py` sets each head on the neck of our man or
woman, blends the skin at the neck and adds a mask that says what is hair.
