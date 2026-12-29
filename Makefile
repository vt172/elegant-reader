# Host simulator and tests:  make sim test
# Kindle binary and package: make kindle package   (needs FBInk, see README)
FBINK ?= ../niluje/fbink
UI = $(wildcard src/ui*.c)
CORE = src/gfx.c src/text.c src/hyph.c src/zip.c src/epub.c src/layout.c src/image.c src/library.c src/dict.c src/search.c src/counts.c $(UI)
CFLAGS = -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Isrc

HOST_PKG = freetype2 harfbuzz zlib
DEPS ?= ../deps
ARM = arm-linux-gnueabihf
ARM_CFLAGS = $(CFLAGS) -march=armv7-a -mfpu=neon -Ibuild/libs-arm/inc -Ibuild/libs-arm/inc/harfbuzz -I$(FBINK)
ARM_LIBS = -static $(FBINK)/Release/static/libfbink.a build/libs-arm/lib.a -lm -lpthread

sim: build/sim
build/sim: $(CORE) src/main_host.c src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) $$(pkg-config --cflags $(HOST_PKG)) $(CORE) src/main_host.c -o $@ $$(pkg-config --libs $(HOST_PKG)) -lm

build/test_core: $(CORE) tests/test_core.c src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -g -fsanitize=address,undefined $$(pkg-config --cflags $(HOST_PKG)) $(CORE) tests/test_core.c -o $@ $$(pkg-config --libs $(HOST_PKG)) -lm

# A tidy-up should change nothing you can see: save the screens before it, compare them after.
build/screens: $(CORE) tests/test_core.c tests/screens.c src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) $$(pkg-config --cflags $(HOST_PKG)) $(CORE) tests/test_core.c tests/screens.c -Wl,--wrap=ui_draw -o $@ $$(pkg-config --libs $(HOST_PKG)) -lm

screens-now: build/screens
	rm -rf build/test-data build/screens.now
	python3 tools/make_test_books.py build/test-books >/dev/null
	SCREENS=build/screens.now ./build/screens assets build/test-books build/test-data >/dev/null

screens-save: screens-now
	cp build/screens.now build/screens.saved
	@wc -l < build/screens.saved | xargs echo screens saved

screens: screens-now
	@cmp -s build/screens.saved build/screens.now && echo "every screen as saved" || { echo "screens differ (or none saved: make screens-save)"; exit 1; }

.PHONY: release screens screens-now screens-save
release:
	sh tools/release_prepare.sh "$(V)" "$(NOTES)"

test-companion:
	sh companion/tests/run.sh

test: build/test_core
	python3 tools/make_test_books.py build/test-books
	ASAN_OPTIONS=detect_leaks=0 ./build/test_core assets build/test-books build/test-data

build/libs-arm/lib.a: tools/build_libs.sh
	DEPS=$(DEPS) sh tools/build_libs.sh build/libs-arm $(ARM)-gcc $(ARM)-g++ $(ARM)-ar -march=armv7-a -mfpu=neon

kindle: build/elegant-reader build/wifi-sync
build/wifi-sync: src/wifisync.c
	@mkdir -p build
	$(ARM)-gcc $(ARM_CFLAGS) $< -o $@ -static
	$(ARM)-strip $@
build/elegant-reader: $(CORE) src/main_kindle.c src/*.h $(FBINK)/Release/static/libfbink.a build/libs-arm/lib.a
	$(ARM)-gcc $(ARM_CFLAGS) $(CORE) src/main_kindle.c -o $@ $(ARM_LIBS)
	$(ARM)-strip $@

# The browser simulator: the same code compiled to WebAssembly, in one HTML file.
build/libs-web/lib.a: tools/build_libs.sh
	DEPS=$(DEPS) sh tools/build_libs.sh build/libs-web emcc em++ emar

web: build/libs-web/lib.a build/test-books
	sh tools/build_web.sh

build/test-books:
	python3 tools/make_test_books.py build/test-books

$(FBINK)/Release/static/libfbink.a:
	touch $(FBINK)/libi2c.built
	$(MAKE) -C $(FBINK) staticlib KINDLE=true MINIMAL=true DRAW=1 IMAGE=1 CROSS_TC=$(ARM) CC=$(ARM)-gcc AR=$(ARM)-gcc-ar RANLIB=$(ARM)-gcc-ranlib

package: build/elegant-reader build/wifi-sync
	sh tools/package.sh

clean:
	rm -rf build dist
.PHONY: sim test kindle web package clean
