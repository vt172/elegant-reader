# Faster Opening Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A book shows its page after laying out only the current chapter.

**Architecture:** `open_book` no longer lays out every chapter. The other chapters are counted one per step between events, and complete counts are saved in `<data>/counts/`.

**Tech Stack:** C (gnu11), FreeType, HarfBuzz; tests in `tests/test_core.c`.

**Spec:** `docs/superpowers/specs/2026-12-29-faster-opening-design.md`

## Global Constraints
- No threads. No new dependencies. Parsing and page turns are not changed.
- Page numbers and totals, once counted, equal today's.
- Nothing redraws by itself when a count finishes.
- A wait for Contents, book search or a highlight is never longer than today's open.
- Build and test with `make test` (address and undefined-behaviour checks on). Expected: `all N checks passed`.
- Work on branch `claude/faster-opening-design`. Do not change `VERSION` or `release/`.

## Review Focus
- The Kindle sleeps mid-count: no counting while asleep, resumes on wake (Task 3, checked by reading the loop).
- A book that is one huge chapter: opens as today, nothing left pending (Task 3 test).
- The data folder cannot be written: the book still opens and counts (Task 2 test).
- A book file replaced under the same name: recounted (Task 2 test).
- A highlight made before the count finishes carries the right page number (Task 3 test).

---

### Task 1: Log how long opening takes

**Files:** Modify `src/ui.c` (`open_book`)

**Produces:** a line on stderr (the Kindle's `log.txt`): `opened "<title>": read <N> ms, layout <N> ms`

- [ ] **Step 1:** In `open_book`, time `epub_open` and everything after it up to `remember`, with `clock_gettime(CLOCK_MONOTONIC)`. Print only when the book was actually read.
- [ ] **Step 2:** Run `make test`. Expected: passes, with `opened "..."` lines in the output.
- [ ] **Step 3:** Commit `src/ui.c`: "Log how long opening a book takes".

This commit is the "before" measurement on the Kindle.

### Task 2: Saved page counts

**Files:** Create `src/counts.h`, `src/counts.c`. Modify `Makefile` (`CORE`), `tools/build_web.sh` (source list), `tests/test_core.c`.

**Produces:**
```c
#define COUNTS_FORMAT 1   /* raise when layout changes */
typedef struct { const char *data_dir, *book_path, *version; const Style *style; } CountsKey;
bool counts_load(const CountsKey *k, int *pages, int chapters);   /* false: count again */
void counts_save(const CountsKey *k, const int *pages, int chapters);
```

- [ ] **Step 1: Write `test_counts`** (call it from `main`), using `book("moby.epub")` and a style as in `test_structure`:
  - `counts_load` is false before any save; after saving `{3,5,7,2}` with 4 chapters it is true and returns those.
  - False after each one of: another `version`; any one `Style` field changed (loop over all eight); chapter count 3; the book file's modified time changed (`utime`) or its size changed (append to a copy).
  - False for a saved file cut short, holding text that is not numbers, or holding a count below 1.
  - `data_dir` set to a path under a regular file: save returns quietly, load is false.
- [ ] **Step 2:** Run `make test`. Expected: fails to build, `counts.h` missing.
- [ ] **Step 3:** Implement. File name `<data_dir>/counts/<FNV-1a of book_path, hex>`. The first line holds the format, version, book size, mtime, `Style` fields, chapter count and book path; all must match. Then one count per line. Create the folder on save; write `<name>.new`, then `rename`.
- [ ] **Step 4:** Run `make test`. Expected: passes.
- [ ] **Step 5:** Commit: "Save and load a book's page counts".

### Task 3: Count in the background

**Files:** Modify `src/ui.h`, `src/ui.c`, `src/main_kindle.c`, `src/main_host.c`, `src/main_web.c`, `tests/test_core.c`.

**Produces:**
```c
bool ui_counting(const Ui *u);   /* chapters are still to be counted */
void ui_count_step(Ui *u);       /* counts one; draws nothing */
```
Inside `ui.c`: `chapter_pages` has one entry per chapter, -1 until counted; `static void finish_count(Ui *u)` runs the remaining steps.

- [ ] **Step 1: Write `test_counting`.** Use its own books folder holding only a copy of `moby.epub`, and a fresh data folder. Open it with `tap(u, &c, 268, 100)`. Read saved progress with `lib_open`. Expected counts come from `layout_chapter` with style `{44,68,832,61,18,10,(int)((2*68+0.65f*44)/0.65f),(int)(340/68)+1}`.
  - Right after opening: `ui_counting(u)`, and saved `pages == 0`.
  - After stepping until `!ui_counting(u)` (at most 4 steps): saved `pages` is the sum of expected counts and `page == 1` plus the counts before the start chapter.
  - The canvas drawn after counting differs from the one drawn before (page number and edges appear).
  - Reopen with another `size.txt`, turn a page before counting: saved `pages` and `finishes` are unchanged, position has moved.
  - With counting pending: opening Contents (tap 268,30 twice) leaves `!ui_counting(u)`; so does searching in the book; a hold on the text writes `highlights.txt` with the same `page N` as after a full count.
  - A one-chapter book (`frankenstein.epub` alone): `!ui_counting(u)` right after opening, saved `pages > 0`.
- [ ] **Step 2:** Run `make test`. Expected: fails to build, `ui_counting` undeclared.
- [ ] **Step 3:** Implement in `ui.c`:
  - `open_book` lays out only the current chapter and records its count.
  - A step lays out the lowest uncounted chapter into a local `Layout` and frees it; `u->lay` is not touched.
  - On the last step call `remember(u)`, which saves progress.
  - While counting: `remember` leaves `page`, `pages` and `finishes` alone; `draw_page` omits the page number and `edges`.
  - `finish_count` is called before `go(u, S_CONTENTS)`, at the start of `find_passages` and at the start of `highlight`.
- [ ] **Step 4:** Loops.
  - `main_kindle.c`: move `asleep` into the poll decision. Timeout is 0 when `ui_counting(u) && !asleep`, else -1. After handling events, if `poll` returned 0, call `ui_count_step(u)`. Do not call `present`.
  - `main_host.c` and `main_web.c`: after each event, `while (ui_counting(u)) ui_count_step(u);` before drawing.
- [ ] **Step 5:** Run `make test`. Expected: passes. Existing UI tests that relied on counts being there at once get the same `while` loop, nothing else.
- [ ] **Step 6:** Commit: "Count pages in the background after a book opens".

### Task 4: Use the saved counts

**Files:** Modify `src/ui.c`, `tests/test_core.c`.

**Consumes:** `counts_load`, `counts_save`, `ui_counting`.

- [ ] **Step 1: Extend `test_counting`:** after a full count, `ui_free`, `ui_new`, open: `!ui_counting(u)` at once and saved `pages` unchanged. With another `size.txt`: `ui_counting(u)` again.
- [ ] **Step 2:** Run `make test`. Expected: FAIL at the first `!ui_counting(u)`.
- [ ] **Step 3:** `open_book` tries `counts_load`; the step that completes a count (including a one-chapter book's) calls `counts_save`. Version is `u->version`.
- [ ] **Step 4:** Run `make test`. Expected: passes.
- [ ] **Step 5:** Commit: "Reuse saved page counts when a book is reopened".

## After the tasks
`make package` for the Kindle needs the ARM toolchain and FBInk (see README); if it is not built here, say so. The before and after timing on the Kindle is the owner's: compare the `opened` lines in `log.txt`.
