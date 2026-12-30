# Working on Elegant Reader

Read `design.md` first: it says what the reader is meant to be, and most "no"s come from it.

## Every day

| | |
|---|---|
| `make sim` | the reader in a window-less simulator, `build/sim assets DATADIR BOOKSDIR` |
| `make test` | the reader's checks, with address and undefined-behaviour sanitisers |
| `make test-companion` | the Mac app's checks |
| `make screens-save`, then `make screens` | proves a tidy-up moved no pixel |
| `make web` | the simulator for a browser |
| `make package` | the Kindle package (needs FBInk and the library sources, see README) |

The simulator reads commands, one a line: `tap X Y`, `hold X Y [X2 Y2]`, `swipe X0 Y0 X1 Y1`, `sleep`, `wake`,
`shot FILE.pgm`. Coordinates are the mockup's, 536 x 724.

## Where things are

| File | What it holds |
|---|---|
| `src/zip.c`, `epub.c`, `layout.c` | a book into chapters, chapters into pages |
| `src/text.c`, `gfx.c`, `image.c`, `hyph.c` | type, pixels, pictures, hyphens |
| `src/library.c`, `counts.c`, `search.c`, `dict.c` | what is remembered and found |
| `src/ui.c` | taps, holds and swipes; the table of screens |
| `src/ui_draw.c` | the toolkit every screen is drawn with |
| `src/ui_book.c`, `ui_read.c`, `ui_words.c` | the open book, its screens, the dictionary |
| `src/ui_library.c`, `ui_device.c` | home and the lists; Device, Wi-Fi, sync, updates |
| `src/ui_internal.h` | what the `ui*.c` files share |
| `src/main_kindle.c`, `main_host.c`, `main_web.c` | the three ways in |
| `companion/` | the Mac app: `er_app.py` (server), `er_mtp.py` (cable and Wi-Fi), `er_meta.py` (books), `index.html` |

## Adding a screen

1. Name it in `Screen` (`ui_internal.h`), before `S_COUNT`.
2. Write `draw_it(Ui *u)` in the `ui_*.c` it belongs to; declare it in `ui_internal.h`.
3. Add its row to `SCREENS` in `ui.c`.
4. To get there: an `A_...` action, a `case` in `act()`, and a `btn()` or `deed()` that names it.
5. If it has pages to turn, a `case` in `swipe()` and under `A_MORE`.
6. A test in `tests/test_core.c` that taps to it.

## Releasing

    make release V="0.61 Ishiguro" NOTES="what changed"

It refuses if GitHub has moved on or the number does not rise, runs both sets of checks and fills
`release/`. Then commit and push: the Mac app and the Kindle update from what is on `main`.
Names are authors, in alphabetical order (`versions.md`).

GitHub runs `make test` and `make test-companion` on every push (`.github/workflows/checks.yml`). It
reports a failure but does not stop a device from updating, so wait for it to pass before a release reaches `main`.
