#!/bin/sh
# Writes release/, which the companion app installs updates from. Run after `make package`.
# Usage: sh tools/release.sh "what changed"   (the version number is in ./VERSION)
set -e
rm -rf release
(cd dist && find extensions documents -type f ! -name gcide.dict ! -name gcide.index) | while read -r f; do
    mkdir -p "release/$(dirname "$f")"
    cp "dist/$f" "release/$f"
done
mkdir -p release/app          # the Mac app updates itself from these
cp companion/er_app.py companion/er_mtp.py companion/er_meta.py companion/check.py \
   companion/index.html companion/icon.icns VERSION release/app/
cp assets/fonts/Regular.ttf assets/fonts/Italic.ttf assets/fonts/Medium.ttf release/app/   # APP_FILES, no more: the app refuses others
python3 - "$(cat VERSION)" "$1" <<'PY'
import hashlib, json, os, sys
files = {}
for top, _, names in os.walk("release"):
    for n in names:
        p = os.path.join(top, n)
        if top == os.path.join("release", "app"):
            continue
        files[os.path.relpath(p, "release")] = hashlib.sha256(open(p, "rb").read()).hexdigest()
app = {n: hashlib.sha256(open(os.path.join("release/app", n), "rb").read()).hexdigest()
       for n in sorted(os.listdir("release/app"))}
json.dump({"version": sys.argv[1], "notes": sys.argv[2], "files": dict(sorted(files.items())), "app": app},
          open("release/manifest.json", "w"), indent=1)
print(len(files), "files in release/")
PY
