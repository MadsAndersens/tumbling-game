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
