import glob
import json
import os

entries = []
for path in glob.glob("build/**/*.o.json", recursive=True):
    text = open(path).read().strip()
    if text.endswith(","):
        text = text[:-1]
    entry = json.loads(text)
    if os.path.isfile(os.path.join(entry["directory"], entry["file"])):
        entries.append(entry)

with open("compile_commands.json", "w") as out:
    json.dump(entries, out, indent=2)
    out.write("\n")
