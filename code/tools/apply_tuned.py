"""Store tuner output for a skill in src/tuned_params.inc.
usage: python3 apply_tuned.py skill_name tune_output.txt [extra key=val ...]"""
import re, sys, os
inc = os.path.join(os.path.dirname(__file__), "..", "src", "tuned_params.inc")
skill, out = sys.argv[1], sys.argv[2]
vals = dict(re.findall(r'\{"(\w+)", ([-0-9.eE]+)\}', open(out).read()))
for kv in sys.argv[3:]:
    k, v = kv.split("="); vals[k] = v
entries = {}
if os.path.exists(inc):
    for m in re.finditer(r'\{"(\w+)", \{(.*?)\}\},\n', open(inc).read()):
        entries[m.group(1)] = dict(re.findall(r'\{"(\w+)", ([-0-9.eE]+)\}', m.group(2)))
entries.setdefault(skill, {}).update(vals)
with open(inc, "w") as f:
    for sk in sorted(entries):
        body = ", ".join('{"%s", %s}' % (k, v) for k, v in entries[sk].items())
        f.write('{"%s", {%s}},\n' % (sk, body))
print(open(inc).read())
