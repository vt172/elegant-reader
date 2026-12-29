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
for f in Regular Italic Medium; do          # beside the script in a download, else in the checkout
    cp "$f.ttf" "$app/Contents/Resources/" 2>/dev/null || cp "../assets/fonts/$f.ttf" "$app/Contents/Resources/"
done
cp VERSION "$app/Contents/Resources/" 2>/dev/null || cp ../VERSION "$app/Contents/Resources/"
cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>Elegant Reader</string>
  <key>CFBundleIdentifier</key><string>local.elegant-reader</string>
  <key>CFBundleExecutable</key><string>elegant-reader</string>
  <key>CFBundleIconFile</key><string>icon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSLocalNetworkUsageDescription</key><string>To sync with your Kindle over Wi-Fi.</string>
  <key>NSAppTransportSecurity</key><dict><key>NSAllowsLocalNetworking</key><true/></dict>
</dict></plist>
PLIST
# The window itself. Needs Apple's compiler: xcode-select --install
swiftc -O -o "$app/Contents/MacOS/elegant-reader" app.swift
# signed as one bundle, so that macOS can tell who is asking for the network
codesign --force --deep -s - "$app"
touch "$app"
echo "$app"
