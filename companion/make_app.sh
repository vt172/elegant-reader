#!/bin/sh
# Builds "Elegant Reader.app" from the files beside this script, into /Applications
# (or ~/Applications). Run it again to update the app.  Usage: sh make_app.sh [folder]
set -e
cd "$(dirname "$0")"
dest=${1:-/Applications}
[ -w "$dest" ] || { dest="$HOME/Applications"; mkdir -p "$dest"; }
app="$dest/Elegant Reader.app"
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp er_app.py er_mtp.py er_meta.py check.py index.html icon.icns "$app/Contents/Resources/"
cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>Elegant Reader</string>
  <key>CFBundleIdentifier</key><string>local.elegant-reader</string>
  <key>CFBundleExecutable</key><string>elegant-reader</string>
  <key>CFBundleIconFile</key><string>icon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>LSUIElement</key><true/>
</dict></plist>
PLIST
# The launcher starts the server and leaves: every double-click then runs it again,
# and a server that is already up is simply shown.
cat > "$app/Contents/MacOS/elegant-reader" <<'RUN'
#!/bin/sh
cd "$(dirname "$0")/../Resources" || exit 1
lib=/opt/homebrew/lib/libmtp.dylib
[ -e "$lib" ] || lib=/usr/local/lib/libmtp.dylib
mkdir -p -m 700 "$HOME/.elegant-reader"
ER_APP=1 ER_LIBMTP="$lib" nohup /usr/bin/python3 -B er_app.py >"$HOME/.elegant-reader/app.log" 2>&1 &
RUN
chmod +x "$app/Contents/MacOS/elegant-reader"
touch "$app"
echo "$app"
