#!/bin/sh
# Assembles the folder to copy to the Kindle: dist/elegant-reader.zip
# The dictionary comes from the Ubuntu/Debian package dict-gcide (GCIDE_DIR to override).
set -e
GCIDE_DIR=${GCIDE_DIR:-/usr/share/dictd}
OUT=dist/extensions/elegant-reader
rm -rf dist && mkdir -p "$OUT/assets"
cp kindle/extensions/elegant-reader/* "$OUT/"
# a screen library built without image support draws nothing: never ship that
if grep -aq "Image support is disabled" build/elegant-reader; then
    echo "FBInk was built without IMAGE=1" >&2; exit 1
fi
cp build/elegant-reader build/wifi-sync "$OUT/"
cp VERSION "$OUT/"
mkdir -p dist/documents && cp kindle/documents/elegant-reader.sh dist/documents/
sed -i "s/^# Name: .*/# Name: Elegant Reader $(cat VERSION)/" dist/documents/elegant-reader.sh   # its name on the Kindle
cp -r assets/fonts assets/hyph_en_US.dic assets/stock-lines.txt "$OUT/assets/"
cp "$GCIDE_DIR/gcide.index" "$OUT/assets/"
zcat "$GCIDE_DIR/gcide.dict.dz" > "$OUT/assets/gcide.dict"
(cd dist && python3 -c "import shutil; shutil.make_archive('../build/elegant-reader', 'zip', '.')" && mv ../build/elegant-reader.zip .)
ls -l dist/elegant-reader.zip
