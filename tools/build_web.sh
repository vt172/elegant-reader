#!/bin/sh
# Compiles the reader to one self-contained HTML file: dist-web/elegant-reader-simulator.html
set -e
GCIDE_DIR=${GCIDE_DIR:-/usr/share/dictd}
W=build/web
rm -rf $W && mkdir -p $W/assets $W/samples dist-web
cp -r assets/fonts assets/hyph_en_US.dic assets/stock-lines.txt $W/assets/
cp "$GCIDE_DIR/gcide.index" "$GCIDE_DIR/gcide.dict.dz" $W/assets/
cp build/test-books/*.epub web/sections.txt $W/samples/
build() {   # $1 output, $2 WASM setting
emcc -O2 -std=gnu11 -Isrc -Ibuild/libs-web/inc -Ibuild/libs-web/inc/harfbuzz \
    src/gfx.c src/text.c src/hyph.c src/zip.c src/epub.c src/layout.c src/image.c src/library.c src/dict.c src/search.c src/ui*.c src/counts.c src/main_web.c \
    build/libs-web/lib.a -o "$1" -sWASM=$2 \
    -sSINGLE_FILE=1 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=134217728 -sTOTAL_STACK=1048576 -sFORCE_FILESYSTEM=1 -lidbfs.js \
    -sEXPORTED_RUNTIME_METHODS=FS --embed-file $W/assets@/assets --embed-file $W/samples@/samples
}
build $W/sim.js 1
# a hosted page may refuse to compile WebAssembly, so that copy is plain JavaScript
mkdir -p dist-web/page && build dist-web/page/sim.js 0
python3 - <<'PY'
# one file that opens by double-clicking: the compiled reader goes inside the page
js = open('build/web/sim.js', encoding='utf-8').read().replace('</script', '<\\/script')
page = open('web/shell.html', encoding='utf-8').read()
open('dist-web/elegant-reader-simulator.html', 'w', encoding='utf-8').write(page.replace('{{{ SCRIPT }}}', '<script>' + js + '</script>'))
open('dist-web/page/index.html', 'w', encoding='utf-8').write(page.replace('{{{ SCRIPT }}}', '<script src="sim.js"></script>'))
PY
ls -l dist-web dist-web/page
