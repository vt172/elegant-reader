#!/bin/sh
# Gets a release ready: version, history, tests, package, release/. It does not commit or push.
# Usage: make release V="0.61 Ishiguro" NOTES="what changed"
set -e
V=$1; NOTES=$2
[ -n "$V" ] && [ -n "$NOTES" ] || { echo 'usage: make release V="0.61 Ishiguro" NOTES="what changed"'; exit 2; }

git fetch -q origin main
[ "$(git rev-list --count HEAD..origin/main)" = 0 ] ||
    { echo "origin/main is ahead: someone else has released. Merge it first."; exit 1; }
git show origin/main:VERSION | python3 -c '
import sys
new, old = sys.argv[1].split()[0], sys.stdin.read().split()[0]
key = lambda v: [int(n) for n in v.split(".")]
if key(new) <= key(old): sys.exit(f"{new} does not come after {old}, the version already published.")
' "$V"

echo "$V" > VERSION
python3 - "$V" "$NOTES" <<'PY'
import re, sys
(number, name), notes = sys.argv[1].split(None, 1), sys.argv[2]
path = "docs/versions.md"
text = re.sub(r"\n\| %s \|.*" % re.escape(number), "", open(path).read())      # run twice: one row
table, tail = text.rsplit("\n\nNext: ", 1)
last = table.rsplit("\n", 1)[1].split("|")[2].strip()
next_letter = tail[0] if name == last else chr(ord(name[0]) + 1)
open(path, "w").write(f"{table}\n| {number} | {name} | {notes} |\n\nNext: {next_letter}.\n")
PY
make test
make test-companion
make package
sh tools/release.sh "$NOTES"
echo "Ready. Look it over, then commit and push."
