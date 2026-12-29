# Render a clip on the figure, next to the real frames

Draws a skill clip (shared clip format, `clips/<skill>.json`) on the game figure and puts it beside the real
video frames at the same instants, so a clip can be judged by eye at normal speed.

| File | What it does |
|---|---|
| `clip_from_motions.py` | Engine motion from the pose tool's `motions.json` to a clip file (a test input and the "before" baseline) |
| `render_clip.mjs` | Renders a clip frame by frame in headless Chromium (Playwright), with the pose tool's `figure.js` and `core.js` |
| `page/` | The page `render_clip.mjs` loads: scene, floor, camera, clip sampling |
| `compare.py` | Real crop, figure and (optionally) the figure over the real frame: two films and a contact sheet |

The figure, textures and three.js come from `poser/web/` (copied once into `.webcache/`). Nothing is fetched
from the network and no port is opened: the page is served from disk under a made-up origin.

    python3 clip_from_motions.py whip engine_whip.json

    node render_clip.mjs --clip whip.json --out frames/ --fps 25 --loops 3 --pxm 200 --size 960x560 --floor-row 500
    node render_clip.mjs --clip whip.json --out frames/ --times 0,0.1,0.2 --follow --yaw 15 --ghost engine_whip.json

    python3 compare.py --frames FRAMES_DIR --track ../data/whip.json --pan ../data/whip_pan.json \
        --times whip --first 21 --last 36 --clip whip.json --ref 24:0 --loop --pxm 93 --yaw 0 --overlay --out out/whip

Run either script without arguments for all options.

## What the comparison does

* The real crop follows the athlete sideways (mid of hips and shoulders from the 2D track, smoothed) and keeps
  the floor on a fixed row. The floor comes from the stretches where the feet stand still; the camera's pan and
  zoom are taken out with the pan file, so the athlete keeps one size. Without a pan file the crop is centred on
  the trunk in both directions.
* The figure is drawn with an orthographic camera at the same pixels per metre and the same floor row, centred
  on its own trunk in the same way. World x (travel) runs left to right; `--yaw` turns the camera about the
  vertical axis (positive = further down the track, so that more of the back of a backward tumbler shows).
* Real frame `N` is clip time `T` (`--ref N:T`), the rest follows from the true frame times. The 2026 video has
  uneven frame steps, so pass `--times whip`, `--times dbt` or `--times long=K`. For a row of whips give one
  reference per landing (`--ref 24:0,37:0.53,51:1.06 --loop`), with `--warp` to stretch the time in between.
* `OUT.mp4` plays at normal speed (one picture per real frame at 25 fps, repeated 3 times), `OUT_slow.mp4` at
  quarter speed with the figure every 0.01 s, `OUT_sheet.jpg` is the contact sheet.

Pixels per metre is not measured here: pass it. The figure is 1.68 m tall.
