# Faster opening of big books: design

## Why
Big books are slow to open. `open_book` (src/ui.c) lays out every chapter to count
pages before showing the first one. On a generated 100-chapter, 3,336-page book on an
x86 computer: reading and parsing 41 ms, laying out all chapters 110 ms. Not yet
measured on the Kindle, which is expected to be several times slower.

## Goal
Show the page after reading the book and laying out only the current chapter.
Page numbers and totals end up exactly as they are today.

Not in scope: saving the parsed text, faster parsing or page turns, Rust.

## Approaches
1. Save the page counts. Small; does nothing for the first open.
2. **1 plus counting in the background (chosen).** Fast first and later opens; page
   numbers arrive late the first time.
3. 2 plus saving the parsed text. Faster still; more storage and upkeep. Later, if needed.

## Saved counts
- One small file per book in `<data>/counts/`, named from a hash of the book's path.
- It records what the counts depend on: a layout format number, the reader's version,
  the book file's size and modified time, every `Style` field, and the chapter count.
  Any mismatch, or a damaged file, means count again.
- Written only when the count is complete, to a temporary file that is then renamed.

## Counting
- One chapter at a time, between events, into a separate `Layout`, so the page on
  screen is untouched. No threads.
- Chapters before the current one first (they give the page number), then the rest.
- New calls `ui_counting()` and `ui_count_step()`. The Kindle loop polls without
  waiting while a count is unfinished, and does not count while asleep.
  The simulator and the host build count all at once.
- Opening another book drops the unfinished count.
- A touch waits for at most the chapter being counted.

## What you see before the count is done
- The page appears without its page number and edge lines. They appear at the next
  page turn after the count finishes. Nothing redraws by itself.
- The library keeps the progress it had. The reading position is saved as usual.
- When the count finishes, progress is saved.
- Contents, searching the book and saving a highlight need page numbers, so they first
  finish the count. That wait is never longer than today's open.
- A book closed before its first count finishes shows as not started until it is
  opened again. Its position is kept.

## Checking it
- Tests: stepwise counts equal counting at once; saved counts are reused; each thing
  they depend on invalidates them; a damaged file is ignored; an unfinished count
  does not overwrite saved progress or add a finish.
- Log how long opening takes to `log.txt`. Time a big book on the Kindle before and
  after; do the logging first.

## Added when 0.60 was merged in
- A book not yet begun is counted in full before its title page, which gives its length.
  The first open of a new book is therefore no faster. Cancel still stops it.
- The footnote screen, like Contents, finishes the count first.
- The footnote and caption sizes are part of what saved counts depend on.

## Left to the builder
File layout of the counts, hash, function names inside `ui.c`.
