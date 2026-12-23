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

Choose a folder on the Mac and press *Sync now*. Books the Kindle lacks, and books whose file in
the folder changed, are listed to be added. A removal is listed only for a book that was in the
folder and no longer is. Nothing changes until *Send to Kindle*; "keep" drops a removal for good.

## As a Mac app

`sh companion/make_app.sh` builds *Elegant Reader.app* into Applications. Opening it shows the
page in the browser; opening it again shows the same one. It quits from the *Quit* button, or
by itself after 15 minutes with no page open. It uses the Mac's own Python and Homebrew's libmtp.

The app looks at `release/` on the main branch when its page opens and offers *Update this app*
when its own files differ. The repository is private, so it needs a GitHub token that can read
it (paste it into the page once). Whoever can push to that branch decides what the app runs.
A change to the launcher or to `Info.plist` still needs `make_app.sh`.
