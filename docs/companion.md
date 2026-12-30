# Companion app for the Mac (approved design)

A program you start on the Mac, which opens in the browser and talks to the Kindle by cable (MTP).

- **Books:** list the EPUBs on the Kindle, add new ones, remove old ones.
- **Sections:** create them, drag books in, write each line. Author lines and text size too.
- **Updates:** say when the reader has a new version and install it in one click.

Rules: nothing changes until "Send to Kindle"; removing a book asks first; reading positions
(`state.tsv`) are never touched; the previous reader is kept so an update can be undone.

Updates come from `release/` on the `main` branch (written by `tools/release.sh`), read with the
user's GitHub sign-in. A downloaded `elegant-reader.zip` works too.

Approaches considered: a native Mac app (nicer, but cannot be built or tested where this is
developed); syncing over Wi-Fi (more to build, costs battery, needs access control).

## Clean up titles

Looks each book up in Open Library (only its title and author are sent), shows what it found
beside what the book says now, and writes the ticked ones into the EPUB files. The first
original of every rewritten book is kept in `~/.elegant-reader/originals`. Sections and author
lines follow the new names; the reader (0.8 or later) rereads the books listed in
`elegant-reader/retitled.txt`, keeping your place.

## A folder to keep in step

Choose a folder on the Mac. While the app is open and the Kindle is there, it looks in the folder
about once a minute and sends what is new or changed, unasked. A removal is never sent unasked: a
book that was in the folder and no longer is waits for *Send to Kindle*; "keep" drops the removal
for good. Nothing is sent by itself while you have changes of your own waiting.

## As a Mac app

`sh companion/make_app.sh` builds *Elegant Reader.app* into Applications: its own window, an icon
in the Dock, and no browser. The window (`companion/app.swift`) runs the same Python server and
shows its page; closing the window quits. It needs Apple's command line tools and Homebrew's libmtp.

The app looks at `release/` on the main branch when its page opens and offers *Update this app*
when its own files differ. If the repository is private, paste in a GitHub token
that can read it. Whoever can push to that branch decides what the app runs.
A change to `app.swift` or to `Info.plist` still needs `make_app.sh`.

## The three pages

*focus* shows the Kindle's first page as it will look: the book last read as a title page, the others
beneath, each with its stock line. That comes from the reader's `state.tsv`, which is only ever read,
and looked at again every twenty seconds while the Kindle is plugged in.
*books* shows as many titles as the window holds, page by page (← and → turn them); clicking selects one or several (Shift for a run), and the foot of the page offers *file under…* and *remove*.
*sections* is edited in place. *kindle* says in sentences what can be changed: the folder, type
size, titles and reader, with rarer things under *more*. A book or folder can be dropped anywhere,
and *send to Kindle* appears only when something is waiting.
