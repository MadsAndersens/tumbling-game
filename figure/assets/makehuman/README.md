# MakeHuman base mesh and targets

`base.obj` (hm08 base mesh) and the four `universal-male-young-*` targets come
from the MakeHuman 1.x repository (github.com/makehumancommunity/makehuman,
`makehuman/data/3dobjs/base.obj` and `makehuman/data/targets/macrodetails/`).
MakeHuman's base mesh and targets are released under **CC0 1.0** (public
domain), so they can be shipped in a commercial game without attribution.
Credit is still given here. Confirm the licence on the MakeHuman site before
release.

`tools/makehuman.py` blends the targets (male, young, muscle 0.7, weight 0)
and `tools/fit_makehuman.py` fits the result to the physics body.

`mh2_targets/*.target` (athletic detail targets: torso, arms, legs, neck, chin,
breast, hip, bodyshapes) and `brown_eye.png` (iris) come from MakeHuman 2
(github.com/makehumancommunity/makehuman2, `data/target/hm08/` and
`data/eyes/hm08/materials/`). Section C of `data/licenses/makehuman_license.txt`
puts these bundled assets under CC0 1.0 too. Same hm08 vertex indexing as `base.obj`.
