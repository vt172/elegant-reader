#!/bin/sh
# Assembles the folder to copy to the Kindle: dist/elegant-reader.zip
# The dictionary comes from the Ubuntu/Debian package dict-gcide (GCIDE_DIR to override).
set -e
GCIDE_DIR=${GCIDE_DIR:-/usr/share/dictd}
OUT=dist/extensions/elegant-reader
rm -rf dist && mkdir -p "$OUT/assets"
cp kindle/extensions/elegant-reader/* "$OUT/"
cp build/elegant-reader "$OUT/"
cp -r assets/fonts assets/hyph_en_US.dic assets/stock-lines.txt "$OUT/assets/"
cp "$GCIDE_DIR/gcide.index" "$OUT/assets/"
zcat "$GCIDE_DIR/gcide.dict.dz" > "$OUT/assets/gcide.dict"
(cd dist && python3 -c "import shutil; shutil.make_archive('elegant-reader', 'zip', '.', 'extensions')")
ls -l dist/elegant-reader.zip
