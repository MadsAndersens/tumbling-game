#!/usr/bin/env python3
"""Judges the passes sent to the scoreboard: plays each one again in the version of the
game it was done in (score_check, ../game/tools). Run by .github/workflows/scoreboard.yml.

  check.py fetch WORK    asks the service for the passes that wait (needs the key)
  check.py judge WORK    plays them; this step never sees the key
  check.py report WORK   tells the service (needs the key)

SCOREBOARD_URL and SCOREBOARD_KEY come from the environment. TUMBLE_CHECKER=<program>:
use this score_check for every version (tests).
"""
import json
import os
import re
import subprocess
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SAME = 0.003   # s: presses this close to somebody else's, on average, are a copy; nobody repeats a pass so exactly [GUESS]


def ask(path, body=None):
    r = urllib.request.Request(os.environ["SCOREBOARD_URL"].rstrip("/") + path, data=body,
                               headers={"Authorization": "Bearer " + os.environ["SCOREBOARD_KEY"], "User-Agent": "scoreboard-check"})
    with urllib.request.urlopen(r, timeout=60) as f:
        return f.read()


def presses(keys):
    lines = [l.split() for l in keys.splitlines()[2:]]
    return [tuple(l[:3]) for l in lines], [int(l[3]) * 1e-6 for l in lines]


def is_copy(a, b):
    (ka, ta), (kb, tb) = presses(a), presses(b)
    return ka == kb and len(ka) > 0 and sum(abs(x - y) for x, y in zip(ta, tb)) / len(ta) < SAME


def checker(work, version):
    """score_check of a released version, built once; None if there is no such release."""
    if os.environ.get("TUMBLE_CHECKER"):
        return Path(os.environ["TUMBLE_CHECKER"])
    if not re.fullmatch(r"\d{1,3}\.\d{1,3}\.\d{1,3}", version):
        return None
    program = work / "checkers" / version
    if program.exists():
        return program
    tag = f"refs/tags/v{version}"
    if subprocess.run(["git", "-C", ROOT, "fetch", "--depth=1", "origin", f"{tag}:{tag}"]).returncode:
        return None
    src, build = work / f"src-{version}", work / f"build-{version}"
    subprocess.run(["git", "-C", ROOT, "worktree", "add", "--detach", src, tag], check=True)
    if not (src / "game/tools/score_check.cpp").exists():
        return None
    subprocess.run(["cmake", "-S", src / "game", "-B", build, "-DCMAKE_BUILD_TYPE=Release"], check=True)
    subprocess.run(["cmake", "--build", build, "-j4", "--target", "score_check"], check=True)
    program.parent.mkdir(parents=True, exist_ok=True)
    (build / "score_check").rename(program)
    return program


def judge(work):
    todo = json.loads((work / "waiting.json").read_text())
    board, results = todo["board"], []
    for p in todo["waiting"]:
        r = {"id": p["id"], "ok": False}
        results.append(r)
        if any(b["player"] != p["player"] and is_copy(p["keys"], b["keys"]) for b in board):
            r["why"] = "This pass is somebody else's."
            continue
        program = checker(work, p["version"])
        if program is None:
            r["why"] = "Only passes from a released version of the game count."
            continue
        f = work / "pass.keys"
        f.write_text(p["keys"])
        try:
            said = subprocess.run([program, f], capture_output=True, text=True, timeout=60).stdout
        except subprocess.TimeoutExpired:
            said = ""
        said = said.removeprefix(f"{f} ").strip()
        m = re.fullmatch(r"ok (\d+)\.(\d\d) (\d+)\.(\d\d) (\d+)\.(\d\d) (.*)", said)
        if m:
            n = [int(x) for x in m.groups()[:6]]
            r.update(ok=True, total=n[0] * 100 + n[1], d=n[2] * 100 + n[3], e=n[4] * 100 + n[5], skills=m[7])
            board.append(p)   # two copies in the same round
        else:
            r["why"] = said[3:] if said.startswith("no ") else "It could not be played again."
        print(p["id"], p["version"], said or "nothing")
    (work / "judged.json").write_text(json.dumps(results))


def main():
    what, work = sys.argv[1], Path(sys.argv[2]).resolve()
    work.mkdir(parents=True, exist_ok=True)
    if what == "fetch":
        got = ask("/waiting")
        (work / "waiting.json").write_bytes(got)
        n = len(json.loads(got)["waiting"])
        print(n, "waiting")
        if os.environ.get("GITHUB_OUTPUT"):
            with open(os.environ["GITHUB_OUTPUT"], "a") as f:
                f.write(f"waiting={n}\n")
    elif what == "judge":
        judge(work)
    elif what == "report":
        ask("/judged", (work / "judged.json").read_bytes())


if __name__ == "__main__":
    main()
