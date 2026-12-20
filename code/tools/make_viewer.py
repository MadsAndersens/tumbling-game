"""Embed a frames JSON (tumble_cli --frames) into a self-contained HTML replay viewer.
usage: python3 make_viewer.py frames.json out.html"""
import json, os, sys
tpl = open(os.path.join(os.path.dirname(__file__), "viewer_template.html")).read()
data = json.load(open(sys.argv[1]))
open(sys.argv[2], "w").write(tpl.replace("__DATA__", json.dumps(data, separators=(",", ":"))))
