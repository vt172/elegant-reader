# Kindle reader: design

## Why
KOReader feels cluttered, slow and laggy. You want an elegant reader with a bold idea
behind it that stays out of your way and gives pleasant surprises.

**The idea: a book, not an app.**

**Not wanted:** clutter, settings screens, anything that flickers or redraws while you
are still choosing, and design that intrudes on the reading.

## Device
Kindle 11th generation, 2024 (basic, 6 in, 1072 x 1448, 300 ppi). Firmware
5.20.0.2.0.1, jailbroken, KOReader installed.

## Approaches considered
- **Engine:** a new face on KOReader (less work, lag likely stays) or **a new reader**
  (more work, best chance of feeling fast). You chose the new reader.
- **Look:** quiet and conventional; "Ink" with large black areas (too intrusive);
  **a book, not an app (you chose this)**.

## Rules for every screen
- EB Garamond. No text settings.
- Nothing redraws while you type or choose. Nothing scrolls; long content has pages.
- Wit (in the voice of Lord Henry Wotton) on the focus page and the section view only.
  Plain words everywhere else.

## Library
- **Footnotes** stand at the foot of their page, under a short rule, in at most half of it; a long one ends
  "… read on", which sets all that page's notes whole.
- **Pictures** sit in the column with their captions; a tap on the middle of one shows it alone.
- **Pictures** are fitted to the screen by the Mac app as it sends them.
- **Memory:** a chapter past 400 KB is read in pieces, unseen. A book with no room to open says so and offers a restart.
- **A new book** is introduced before it opens: title, author, the number of pages, and "Open" close under them.
- **Home:** the current book as a title page with the line where you stopped, three
  other books, then "All books" and "Search".
  With books in focus (four at most) it is the same page holding only those, last read first,
  each with its stock line.
- **All books:** four views, recent first:
  - *recent:* each book with how far you are, in plain words, pages of four.
  - *author:* each name in capitals over its number of books, set like the titles;
  - *title:* compact list of nine, each with author and status.
- **Search:** titles and authors only. Type the whole word, press "search".
  Results are listed as title and author.
- **Customising** sections and their lines is done on your computer.
- **Stock lines** (`stock-lines.txt`): 200, 25 for each of eight stages: not started,
  just begun (under 20%), a third (20-45%), half (45-75%), nearly done (over 75%),
  finished, read again, set aside (unopened for 30 days). Each book is dealt one line
  per stage when it is added, and they are saved, so its line only changes when its
  stage does. No two books share a line until there are more than 25 books.

## Reading
- **Page:** text, page number, and fine lines on each edge for pages read and left.
  Justified and hyphenated.
- **Chapter opening:** large number, italic title, three-line drop capital.
- **Menu:** Library, Contents, Device above the page; chapter and time left below.
- **Header:** every screen's top line is drawn by one piece of code: spaced capitals, one baseline, margins of 60.
  Left goes back, right goes elsewhere, the middle names a page only when nothing below does.
- **Footer:** likewise one piece of code, one baseline. What the page does in the middle (search, Done, Restart, Look
  again); "1 of 3" at the left and "more" at the right. The keyboards keep their own.
- **Over the library:** the same tap near the top brings Device; on the first page, Close too.
  The text does not move.
- **Contents:** a printed table of contents, no side lines. Parts are headings (number in small italic, name large);
  every chapter laid out beneath, nothing to open. Your place in italic with a leaf. BACK in capitals,
  as everywhere; "search" at the foot.
- **Nothing in focus:** one sentence and "Choose a book". The chooser takes a book on a tap, with
  "Find a title" for large libraries; while a place is free the focus page offers "add another".
  With no books at all, the page says how they arrive.
- **Holding a book:** "I have finished it" or take it out of focus, each with a short goodbye.
- **Device:** Back at the top left and no title. The page says how things stand, in three large sentences: "The page is
  white", "Wi-Fi is on", "Sync is off". The underlined word is the switch; hold Wi-Fi or Sync for its own screen.
  A colophon below: the version, "Look for a newer one", the battery. Brightness on the footer's baseline, between
  "dim" and "bright". The small lines are one paragraph.
  The light changes while you drag; the knob redraws when you lift your finger.
- **Dictionary:** hold a word to open a page for it, split into pages if long.
- **Chapter end:** ornament, your time for this chapter, estimate for the next.
- **Asleep:** the last line you read, set large.

## Not drawn in the mockup
- Tap or swipe to turn pages.
- Slide along the left edge for brightness.
- Press, hold and drag to highlight; saved to a text file.
- "Close" in the library returns to the normal Kindle screen.

## Not included
PDF, comics, copy-protected books, store, sync, searching the words inside every book at once,
themes other than dark mode.

## How it is built (my calls)
- A small native app in C, started from KUAL (I assume it is installed).
- Our own small EPUB layout on FreeType and HarfBuzz (changed from MuPDF while building:
  lighter, and the typography is entirely ours). FBInk drives the screen (GPL).
- Cross-compiled with Ubuntu's ARM compiler as one static program.
- Page numbers come from our own layout, so they differ from printed editions.
- The dictionary is GCIDE, the GNU dictionary (not yet downloaded or tried).
- Sections are a plain text file on the Kindle that you edit from your computer.
- "search" in Contents looks for words in the open book: each place on one line, the word in
  the middle and its page at the end, under its chapter's name. Tap a line to go there.
- KOReader stays installed as your fallback. Code goes in a new private repository.

## Risks, all unverified
- Replacing the Kindle's sleep picture.
- Switching airplane mode, Wi-Fi and light from our own app.
- Speed, touch and flicker: I can only simulate; you check them on the Kindle.

## Order of work
1. One page on the Kindle, in a few sizes, to prove it runs and feels fast.
2. Page turning and remembering your place.
3. Page edges, chapter openings and endings.
4. Library, menu, contents, search, device controls.
5. Dictionary, highlights, sleep screen.

## Done means
Page turns feel quicker than KOReader, and the screens match the mockup.

## Where things are

`src/`: `zip`, `epub`, `layout` turn a book into pages; `text`, `gfx`, `image`, `hyph` put them on screen;
`library`, `counts`, `search`, `dict` remember and find. The interface is `ui*.c`: `ui.c` takes events,
`ui_draw.c` is the toolkit, and `ui_book`, `ui_read`, `ui_words`, `ui_library`, `ui_device` each own
their screens. `main_kindle`, `main_host` and `main_web` are the three ways in.
