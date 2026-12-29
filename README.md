# Elegant Reader

A small EPUB reader for a jailbroken Kindle (11th generation, 2024). A book, not an app.
The design is in [docs/design.md](docs/design.md).

## Try it on a computer
Open `elegant-reader-simulator.html` in a current browser. It is the same code as the
Kindle program, compiled to WebAssembly. Build it with `make web`.

## Put it on the Kindle
Requires the jailbreak, plus either KUAL or scriptlet support (from the Universal Hotfix).
Keep KOReader installed as a fallback.

1. Unzip `elegant-reader.zip` and copy the `extensions` folder to the Kindle's drive,
   merging it with the one already there. Without KUAL, also copy
   `documents/elegant-reader.sh` into the Kindle's `documents` folder.
2. Put EPUB books anywhere under `documents`.
3. Eject, then choose **Elegant Reader** in KUAL, or tap it in your library. "close" in the library returns you.

If the screen stops responding, hold the power button until the Kindle restarts.
The log is `elegant-reader/log.txt` on the Kindle's drive.

## The companion app (Mac)
Manages books, sections and updates over the cable. Needs [Homebrew](https://brew.sh); the first
run installs Python and libmtp. Quit OpenMTP first.

    sh companion/start.command check   # can the Mac talk to the Kindle?
    sh companion/start.command         # the app

To publish an update: raise `VERSION`, `make package`, `sh tools/release.sh "what changed"`, commit and push.

Without the cable, with the Kindle on the same Wi-Fi as the Mac: on Device, hold **Sync** to open its screen,
or tap it to leave it on while you read (new books appear once you are back in the library; it pauses while the
Kindle sleeps. With the Sync screen open they appear by themselves, a few seconds after the Mac has finished). The app finds the Kindle and works as it does over the cable. The connection is not encrypted,
so use it on a network you trust.

## The Littré (French books)
An add-on, not part of the package. In the app, under **kindle**, press *add it*: the Mac downloads
[XMLittré](https://github.com/funkypitt/xmlittre-data) and the word forms of
[Lexique383](http://www.lexique.org), makes the dictionary and puts it on the Kindle (about 32 MB).
In a French book (judged from the chapter you are reading, whatever the file says it is), holding a word then looks it up in the Littré: the senses, with one
quotation for each. *aimaient*, *yeux* and *l’homme* find their headwords. The longest entries run to
many pages. *take it off* removes it.

## Customising by hand
In the Kindle's `elegant-reader` folder:

- `sections.txt`: `# Name | line`, then one book title per line.
- `authors.txt`: `Author Name | line`
- `size.txt`: text size, 18 to 30 (22 is the default).
- `highlights.txt` is written by the reader.

## Building
Ubuntu 24.04:

    apt-get install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf emscripten dict-gcide \
        libfreetype-dev libharfbuzz-dev zlib1g-dev pkg-config
    mkdir ../deps && (cd ../deps && apt-get source zlib freetype harfbuzz)
    git clone https://github.com/NiLuJe/FBInk ../niluje/fbink

    make test      # unit and screen-walk tests, with memory checks
    make package   # dist/elegant-reader.zip
    make web       # dist-web/elegant-reader-simulator.html

## Licences
Elegant Reader is free software under the GPL, version 3 or later (`LICENSE`).

The Kindle program links [FBInk](https://github.com/NiLuJe/FBInk) (GPL-3.0-or-later), so
a distributed build falls under the GPL. EB Garamond is under the OFL
(`assets/fonts/OFL.txt`). FreeType (FTL) and HarfBuzz (MIT) are linked in. The
dictionary is GCIDE (GPL), and hyphenation patterns come from `hyphen-en-us`.
`stb_image` (public domain) and zlib are used too.
The Littré add-on is XMLittré by François Gannaz, littre.org (CC BY-SA 3.0), with forms from
Lexique383 (CC BY-SA 4.0).
Packages include the dictionary; the repository does not.
