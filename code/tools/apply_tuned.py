"""Store tuner output for a skill in src/tuned_params.inc.
usage: python3 apply_tuned.py skill_name tune_output.txt [--idx N] [extra key=val ...]
--idx N: only the values the tuner printed for element N (multi-element tunes)"""
import re, sys, os
inc = os.path.join(os.path.dirname(__file__), "..", "src", "tuned_params.inc")
skill, out = sys.argv[1], sys.argv[2]
rest = sys.argv[3:]
text = open(out).read()
if rest[:1] == ["--idx"]:
    idx = rest[1]; rest = rest[2:]
    text = "\n".join(l for l in text.splitlines() if re.match(r"\s*%s \{" % idx, l))
vals = dict(re.findall(r'{"([\w.]+)", ([-0-9.eE]+)\}', text))
for kv in rest:
    k, v = kv.split("="); vals[k] = v
entries = {}
if os.path.exists(inc):
    for m in re.finditer(r'\{"(\w+)", \{(.*?)\}\},\n', open(inc).read()):
        entries[m.group(1)] = dict(re.findall(r'{"([\w.]+)", ([-0-9.eE]+)\}', m.group(2)))
entries.setdefault(skill, {}).update(vals)
with open(inc, "w") as f:
    for sk in sorted(entries):
        body = ", ".join('{"%s", %s}' % (k, v) for k, v in entries[sk].items())
        f.write('{"%s", {%s}},\n' % (sk, body))
print(open(inc).read())
