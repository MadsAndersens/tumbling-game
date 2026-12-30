#!/usr/bin/env python3
"""Tests the service and check.py against a local copy of the service (README.md says how to start it)."""
import json
import os
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
from pathlib import Path

URL = "http://127.0.0.1:8799"
KEY = "0123456789abcdef0123456789abcdef"
HERE = Path(__file__).resolve().parent
KEYS = (HERE / "test_pass.keys").read_text()
os.environ.update(SCOREBOARD_URL=URL, SCOREBOARD_KEY=KEY, no_proxy="127.0.0.1")
failed = 0


def ask(path, body=None, key=""):
    r = urllib.request.Request(URL + path, data=None if body is None else body.encode(), headers={"Authorization": "Bearer " + key} if key else {})
    try:
        with urllib.request.urlopen(r, timeout=30) as f:
            return f.read().decode()
    except urllib.error.HTTPError as e:
        return str(e.code)


def send(player, keys=KEYS, name="5 25 42", version="0.0.1"):
    return ask("/send", f"scoreboard 1\nversion {version}\nplayer {player * 32}\nname {name}\n{keys}")


def moved(by):   # every press a little later
    lines = KEYS.splitlines()
    return "\n".join(lines[:2] + [" ".join(l.split()[:3] + [str(int(l.split()[3]) + by)]) for l in lines[2:]]) + "\n"


def judge():
    with tempfile.TemporaryDirectory() as work:
        for step in ("fetch", "judge", "report"):
            subprocess.run([sys.executable, HERE / "check.py", step, work], check=True, stdout=subprocess.DEVNULL)


def check(what, ok):
    global failed
    failed += not ok
    print("ok  " if ok else "FAIL", what)


check("starts empty", json.loads(ask("/waiting", key=KEY))["waiting"] == [] and ask("/best?level=2") + ask("/best?level=1") + ask("/best?level=0") == "ok\n" * 3)
check("a pass is taken", send("a") == "ok\n")
check("the same one again is not", send("a").startswith("no "))
check("nor rubbish", all(s.startswith("no ") for s in (ask("/send", "hello"), send("b", name="40 1 1"), send("b", name="1 1 1'"), send("b", keys="x" * 20000), send("B"))))
check("nor the air track", send("b", KEYS.replace(KEYS.splitlines()[1], " ".join(["2 1 1 1 1 0"]))).startswith("no "))
check("nobody sees it yet", all(ask(f"/best?level={l}") == "ok\n" for l in range(3)))
check("judging needs the key", ask("/waiting") == "403" and ask("/judged", "[]") == "403" and ask("/waiting", key="x" * 32) == "403")
check("a copy is taken in", send("c", moved(700)) == "ok\n")
judge()
level = KEYS.splitlines()[1].split()[3]
rows = ask(f"/best?level={level}").splitlines()[1:]
check("one is on the board, with its score", len(rows) == 1 and int(rows[0].split()[1]) > 1000)
check("the copy is refused", "somebody else's" in ask("/mine", "c" * 32))
check("the player is told his place", ask("/mine", "a" * 32).splitlines()[1].split()[1::3] == ["1", "1"])
check("everybody can get the keys", ask("/keys?id=" + rows[0].split()[0]) == "ok\n" + KEYS)
ask("/forget", "c" * 32)
check("only the player can delete it", len(ask(f"/best?level={level}").splitlines()) == 2)
ask("/forget", "a" * 32)
check("and then it is gone", ask(f"/best?level={level}") == "ok\n" and ask("/mine", "a" * 32) == "ok\n")
print(failed, "failed")
sys.exit(failed != 0)
