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
