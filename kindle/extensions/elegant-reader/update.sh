#!/bin/sh
# Fetches the newest release over Wi-Fi. What it prints is shown on the Kindle's screen.
# Nothing is touched until every file has arrived whole. Usage: update.sh ROOT  (/mnt/us)
# Exit: 0 installed, 2 already the newest, anything else failed.
ROOT=$1
APP=$ROOT/extensions/elegant-reader
STAGE=$ROOT/elegant-reader/update
REPO=vt172/elegant-reader

fail() { echo "$1"; rm -rf "$STAGE"; exit 1; }
get() { curl -fsSL --connect-timeout 20 --max-time 300 -o "$2" "$1"; }
sum_of() { sha256sum "$1" 2>/dev/null | cut -d' ' -f1; }
LOG=$ROOT/elegant-reader/update-log.txt
# The Kindle's storage may refuse to write over a file in use: move the old one aside and try again.
put() {
    mv -f "$1" "$2" 2>>"$LOG" && return 0
    mv -f "$2" "$2.was" 2>>"$LOG" || return 1
    mv -f "$1" "$2" 2>>"$LOG" && { rm -f "$2.was" 2>>"$LOG"; return 0; }
    mv -f "$2.was" "$2" 2>>"$LOG"
    return 1
}

command -v curl >/dev/null 2>&1 || fail "This Kindle cannot download."
rm -rf "$STAGE"
mkdir -p "$STAGE" || fail "There is no room to work in."
: >"$LOG"
echo "Looking for a newer version."

# name the release by its commit: the file host serves stale copies of "main" for minutes
if [ -z "$BASE" ]; then
    newest=main
    if get "https://github.com/$REPO.git/info/refs?service=git-upload-pack" "$STAGE/refs"; then
        sha=$(tr '\000' '\n' <"$STAGE/refs" | sed -n 's|.*\([0-9a-f]\{40\}\) refs/heads/main$|\1|p' | head -n 1)
        newest=${sha:-main}
    fi
    BASE=https://raw.githubusercontent.com/$REPO/$newest/release
fi
get "$BASE/manifest.json" "$STAGE/manifest" || fail "GitHub is out of reach. Is Wi-Fi on?"

version=$(sed -n 's/^ *"version": "\(.*\)",$/\1/p' "$STAGE/manifest")
[ -n "$version" ] || fail "The answer made no sense."
if [ "$version" = "$(cat "$APP/VERSION" 2>/dev/null)" ]; then
    rm -rf "$STAGE"
    echo "You have the newest: $version."
    exit 2
fi
sed -n '/"files": {/,/}/s/^ *"\([^"]*\)": "\([0-9a-f]\{64\}\)",\{0,1\}$/\2 \1/p' "$STAGE/manifest" >"$STAGE/list"
grep -q ' extensions/elegant-reader/elegant-reader$' "$STAGE/list" || fail "The answer made no sense."

echo "Fetching $version."
: >"$STAGE/changed"
while read -r sum path; do
    case $path in
        *..*) fail "The update tried to stray." ;;
        extensions/elegant-reader/*|documents/elegant-reader.sh) ;;
        *) fail "The update tried to stray." ;;
    esac
    [ "$(sum_of "$ROOT/$path")" = "$sum" ] && continue
    mkdir -p "$STAGE/$(dirname "$path")"
    get "$BASE/$path" "$STAGE/$path" || fail "A download was cut short. Nothing changed."
    [ "$(sum_of "$STAGE/$path")" = "$sum" ] || fail "A file arrived damaged. Nothing changed."
    echo "$path" >>"$STAGE/changed"
done <"$STAGE/list"

trap '' INT TERM        # from here it finishes, whatever is tapped
echo "Installing."
# run.sh goes back to the old reader if the new one never shows a page
if grep -qx extensions/elegant-reader/elegant-reader "$STAGE/changed"; then
    cp "$APP/elegant-reader" "$APP/elegant-reader.old" || fail "There is no room to keep the old one."
    : >"$APP/trial"
fi
# the version last, so that a half-done update is simply done again
grep -v '/VERSION$' "$STAGE/changed" >"$STAGE/order"
grep '/VERSION$' "$STAGE/changed" >>"$STAGE/order"
while read -r path; do
    mkdir -p "$ROOT/$(dirname "$path")"
    put "$STAGE/$path" "$ROOT/$path" && continue
    # the library's shortcut only carries the reader's name: not worth stopping for
    [ "$path" = documents/elegant-reader.sh ] && { cat "$STAGE/$path" >"$ROOT/$path"; continue; } 2>>"$LOG"
    rm -f "$APP/trial"
    fail "Could not write ${path##*/}."
done <"$STAGE/order"
rm -rf "$STAGE"
echo "$version is ready."
