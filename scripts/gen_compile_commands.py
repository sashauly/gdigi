import glob
import json

entries = []
for path in glob.glob("build/*.o.json"):
    text = open(path).read().strip()
    if text.endswith(","):
        text = text[:-1]
    entries.append(json.loads(text))

with open("compile_commands.json", "w") as out:
    json.dump(entries, out, indent=2)
    out.write("\n")
