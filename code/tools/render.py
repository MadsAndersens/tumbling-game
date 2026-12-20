"""Render a frames JSON (from tumble_cli --frames) to side-view panels, one per skill.
usage: python3 render.py frames.json out.png [frame_step_s]"""
import json, sys
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
d = json.load(open(sys.argv[1]))
out = sys.argv[2]
step = float(sys.argv[3]) if len(sys.argv) > 3 else 0.04
fr = d["frames"]
skills = sorted(set(f["skill"] for f in fr))
fig, axes = plt.subplots(len(skills), 1, figsize=(14, 3.2 * len(skills)), squeeze=False)
for ax, sk in zip(axes[:, 0], skills):
    fs = [f for f in fr if f["skill"] == sk]
    t0 = fs[0]["t"]; last = -1e9
    sel = []
    for f in fs:
        if f["t"] - last >= step - 1e-9:
            sel.append(f); last = f["t"]
    for k, f in enumerate(sel):
        off = k * 0.45  # spread frames in time
        c = plt.cm.viridis(k / max(1, len(sel) - 1))
        x0 = f["com"][0]
        for i, s in enumerate(f["seg"]):
            ax.plot([s[0] - x0 + off, s[3] - x0 + off], [s[2], s[5]], "-", color=c, lw=2.2 if i < 4 else 1.3)
        ax.plot(off, f["com"][2], "o", color="r", ms=2)
        ax.text(off, -0.25, "%.2f" % (f["t"] - t0), fontsize=6, ha="center")
        if f["grf"] > 1:
            ax.plot([off - 0.15, off + 0.15], [0, 0], "-", color="orange", lw=3)
    ax.axhline(0, color="k", lw=1)
    ax.set_aspect("equal")
    ax.set_ylim(-0.35, 2.8)
    name = d["skills"][sk] if sk < len(d["skills"]) else "?"
    ax.set_title("%s   (frames every %.0f ms; orange = in contact)" % (name, step * 1000), fontsize=9)
    ax.set_xticks([])
fig.suptitle(" -> ".join(d["skills"]) + ("  (CRASH)" if d["crashed"] else ""))
fig.tight_layout()
fig.savefig(out, dpi=70)
