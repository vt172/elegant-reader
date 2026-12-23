#!/bin/sh
# Builds static zlib, FreeType and HarfBuzz from source, with only what the reader needs.
# usage: build_libs.sh OUT_DIR CC CXX AR [extra compiler flags]
# Sources: set ZLIB_SRC, FREETYPE_SRC, HARFBUZZ_SRC (on Ubuntu: apt-get source zlib freetype harfbuzz).
set -e
OUT=$(mkdir -p "$1" && cd "$1" && pwd); CC=$2; CXX=$3; AR=$4; shift 4; FLAGS="-O2 $*"
DEPS=${DEPS:-../deps}
ZLIB_SRC=${ZLIB_SRC:-$(ls -d $DEPS/zlib-*/ | head -1)}
FREETYPE_SRC=${FREETYPE_SRC:-$(ls -d $DEPS/freetype-*/ | head -1)}
HARFBUZZ_SRC=${HARFBUZZ_SRC:-$(ls -d $DEPS/harfbuzz-*/ | head -1)}
mkdir -p "$OUT/obj" "$OUT/inc/freetype/config"
cp "$ZLIB_SRC"/zlib.h "$ZLIB_SRC"/zconf.h "$OUT/inc/"
for f in adler32 crc32 inffast inflate inftrees zutil; do
    $CC $FLAGS -DHAVE_UNISTD_H -c "$ZLIB_SRC/$f.c" -o "$OUT/obj/z_$f.o"
done
cp -r "$FREETYPE_SRC"/include/ft2build.h "$OUT/inc/"
cp -r "$FREETYPE_SRC"/include/freetype/. "$OUT/inc/freetype/"
printf 'FT_USE_MODULE(FT_Driver_ClassRec, tt_driver_class)\nFT_USE_MODULE(FT_Module_Class, sfnt_module_class)\nFT_USE_MODULE(FT_Module_Class, psnames_module_class)\nFT_USE_MODULE(FT_Renderer_Class, ft_smooth_renderer_class)\n' > "$OUT/inc/freetype/config/ftmodule.h"
# our fonts are not compressed
sed -i 's/^#define FT_CONFIG_OPTION_USE_ZLIB/\/* no zlib *\//' "$OUT/inc/freetype/config/ftoption.h"
for f in base/ftsystem base/ftinit base/ftdebug base/ftbase base/ftbitmap base/ftmm truetype/truetype sfnt/sfnt smooth/smooth psnames/psnames; do
    $CC $FLAGS -DFT2_BUILD_LIBRARY -I"$OUT/inc" -c "$FREETYPE_SRC/src/$f.c" -o "$OUT/obj/ft_$(basename $f).o"
done
mkdir -p "$OUT/inc/harfbuzz"
cp "$HARFBUZZ_SRC"/src/*.h "$OUT/inc/harfbuzz/"
sed -e 's/@HB_VERSION_MAJOR@/8/' -e 's/@HB_VERSION_MINOR@/3/' -e 's/@HB_VERSION_MICRO@/0/' -e 's/@HB_VERSION@/8.3.0/' \
    "$HARFBUZZ_SRC/src/hb-version.h.in" > "$OUT/inc/harfbuzz/hb-version.h" 2>/dev/null || true
[ -f "$OUT/inc/harfbuzz/hb-features.h" ] || : > "$OUT/inc/harfbuzz/hb-features.h"
$CXX $FLAGS -std=c++11 -fno-exceptions -fno-rtti -fno-threadsafe-statics -DHAVE_FREETYPE -DHB_NO_MT \
    -I"$OUT/inc" -I"$OUT/inc/harfbuzz" -c "$HARFBUZZ_SRC/src/harfbuzz.cc" -o "$OUT/obj/harfbuzz.o"
rm -f "$OUT/lib.a"
$AR rcs "$OUT/lib.a" "$OUT"/obj/*.o
