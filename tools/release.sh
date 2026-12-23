#!/bin/sh
# Writes release/, which the companion app installs updates from. Run after `make package`.
# Usage: sh tools/release.sh "what changed"   (the version number is in ./VERSION)
set -e
rm -rf release
(cd dist && find extensions documents -type f ! -name gcide.dict ! -name gcide.index) | while read -r f; do
    mkdir -p "release/$(dirname "$f")"
    cp "dist/$f" "release/$f"
done
python3 - "$(cat VERSION)" "$1" <<'PY'
import hashlib, json, os, sys
files = {}
for top, _, names in os.walk("release"):
    for n in names:
        p = os.path.join(top, n)
        files[os.path.relpath(p, "release")] = hashlib.sha256(open(p, "rb").read()).hexdigest()
json.dump({"version": sys.argv[1], "notes": sys.argv[2], "files": dict(sorted(files.items()))},
          open("release/manifest.json", "w"), indent=1)
print(len(files), "files in release/")
PY
