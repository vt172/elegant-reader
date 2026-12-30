#!/usr/bin/env python3
"""Elegant Reader companion: books, sections and updates, over the cable."""
import contextlib
import hashlib
import io
import json
import os
import posixpath
import re
import secrets
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import webbrowser
import zipfile
import xml.etree.ElementTree as ET
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import er_meta
from er_mtp import DeviceError, open_device, SYNC_PORT, WifiDevice, find_kindles

HERE = os.path.dirname(os.path.abspath(__file__))
HOME = os.environ.get("ER_HOME") or os.path.expanduser("~/.elegant-reader")
APP = "extensions/elegant-reader"
DATA = "elegant-reader"
REPO = "vt172/elegant-reader"
# The plain file host, not api.github.com: that one allows 60 requests an hour, and one update takes 14.
API = os.environ.get("ER_API")            # tests stand in their own release
REFS = f"https://github.com/{REPO}.git/info/refs?service=git-upload-pack"
# The Littré add-on is made here from these, each pinned and checked.
LITTRE_XML = "https://codeload.github.com/funkypitt/xmlittre-data/zip/b44d144d12a153799e2c8f357ea91b049f8d83e2"
LITTRE_XML_SUM = "4e8fa28c287e5a0be67d6752a47649e3f78efa777fc551498fe57f13368af90c"                  # of the letters' files, one after another
LEXIQUE = ("https://files.pythonhosted.org/packages/dc/03/77f94be96bac73e7e95a1751fa7b26fc288c313e9d9ce559e252e49ee227/"
           "pylexique-1.5.1-py3-none-any.whl")
LEXIQUE_SUM = "41ae25154858101b376106d2bf24c21ff33df98623fe69e7d09256e7d4d8eebc"
LITTRE_FILES = ("littre.dict", "littre.forms", "littre.index")     # the index last: with it, it is there



def book_meta(path, filename):
    """Title and author the way the reader itself names them."""
    title = author = ""
    try:
        with zipfile.ZipFile(path) as z:
            box = ET.fromstring(z.read("META-INF/container.xml"))
            opf = next(e.get("full-path") for e in box.iter() if e.tag.endswith("rootfile"))
            for e in ET.fromstring(z.read(opf)).iter():
                tag = e.tag.rsplit("}", 1)[-1]
                if tag == "title" and not title:
                    title = (e.text or "").strip()
                elif tag == "creator" and not author:
                    author = (e.text or "").strip()
    except Exception:          # an odd or damaged book still gets a name
        pass
    return title or filename.split(".")[0], author or "Unknown"


def _read(path):
    with open(path, "rb") as f:
        return f.read()


def one_line(text):
    return re.sub(r"\s*[\r\n\t]+\s*", " ", str(text)).replace(" | ", " / ").strip()


def parse_sections(text):
    out = []
    for line in text.splitlines():
        if line.startswith("# "):
            name, _, words = line[2:].partition(" | ")
            out.append({"name": name, "line": words, "titles": []})
        elif line and not line.startswith(";") and out:
            out[-1]["titles"].append(line)
    return out


def format_sections(sections):
    lines = []
    for s in sections:
        name = one_line(s["name"])
        if not name:
            continue
        words = one_line(s.get("line", ""))
        lines.append(f"# {name} | {words}" if words else f"# {name}")
        lines += [t for t in (one_line(t) for t in s.get("titles", [])) if t and not t.startswith((";", "# "))]
        lines.append("")
    return "\n".join(lines)


def parse_authors(text):
    pairs = (l.partition(" | ") for l in text.splitlines() if " | " in l and not l.startswith(";"))
    return [[name, words] for name, _, words in pairs]


STATUS = ("unopened", "just begun", "a third read", "halfway", "nearly there", "finished", "read twice", "set aside")


def parse_reading(text, stock, now):
    """Where you are in each book, from the reader's own state.tsv, in the words of its home page
    (lib_stage and lib_line in src/library.c): {path on the Kindle: details}."""
    lines, out = [], {}
    for line in stock.splitlines():
        if line.startswith("#"):
            lines.append([])
        elif line and lines:
            lines[-1].append(line)
    for row in text.splitlines():
        f = row.split("\t")
        if f[0] != "book" or len(f) < 13:
            continue
        try:
            page, pages, finishes, deal, opened = map(int, f[7:12])
        except ValueError:
            continue
        if not opened or pages <= 0:
            stage = 0
        elif page >= pages:
            stage = 6 if finishes >= 2 else 5
        elif now - opened > 30 * 86400:
            stage = 7
        else:
            done = page * 100 // pages
            stage = 1 if done < 20 else 2 if done < 45 else 3 if done <= 75 else 4
        words = lines[stage] if stage < len(lines) else []
        at = (deal * 7 + stage * 3) % 25
        out[f[1].partition("/mnt/us/")[2] or f[1]] = {
            "opened": opened, "page": page, "pages": pages, "status": STATUS[stage], "quote": f[12] if opened else "",
            "line": words[at] if at < len(words) else ""}
    return out


def fingerprint(path):
    """What is in an EPUB, from the zip's table of contents alone: a few kilobytes are read
    however big the book is, and a mere change of date does not count."""
    with zipfile.ZipFile(path) as z:
        inside = sorted((i.filename, i.CRC, i.file_size) for i in z.infolist())
    return hashlib.sha256(repr(inside).encode()).hexdigest()


# What an app update may replace: these files beside this one, and nothing else.
FONTS = ("Regular.ttf", "Italic.ttf", "Medium.ttf")
APP_FILES = ("er_app.py", "er_mtp.py", "er_meta.py", "check.py", "index.html", "icon.icns", "VERSION") + FONTS


# Scrambled fonts are listed as "encryption" too, but such a book opens like any other.
FONT_SCRAMBLING = {"http://www.idpf.org/2008/embedding", "http://ns.adobe.com/pdf/enc#RC"}


def is_protected(path):
    """True if something other than a font is encrypted. A book that cannot be examined is not."""
    try:
        with zipfile.ZipFile(path) as z:
            if "META-INF/encryption.xml" not in z.namelist():
                return False
            listed = ET.fromstring(z.read("META-INF/encryption.xml"))
    except (zipfile.BadZipFile, ET.ParseError, OSError, KeyError, RuntimeError):
        return False
    return any(e.get("Algorithm") not in FONT_SCRAMBLING
               for e in listed.iter() if e.tag.endswith("EncryptionMethod"))


def newest_commit(refs):
    """The commit main points at, from git's own list of branches."""
    found = re.search(rb"([0-9a-f]{40}) refs/heads/main\n", refs)
    return found[1].decode() if found else None


def safe_name(name):
    name = re.sub(r'[\\/:*?"<>|\x00-\x1f]', " ", os.path.basename(name)).strip().lstrip(".")
    stem, ext = os.path.splitext(name)
    return (stem[:120] or "book") + ext.lower()


def _folder_names(sync):
    """What the folder calls the book at a Kindle path: the same, unless the file was renamed."""
    back = {kindle: folder for folder, kindle in sync.get("alias", {}).items()}
    return lambda path: back.get(safe_name(path), safe_name(path))


def _copies(folder, name):
    return [os.path.join(top, n) for top, _, names in os.walk(folder) for n in names
            if n.lower().endswith(".epub") and not n.startswith(".") and safe_name(n) == name]


class Companion:
    def __init__(self, device):
        self.device = device
        self.cable = device            # self.device is this, or the Kindle over Wi-Fi
        self.lock = threading.Lock()
        self.answers = threading.Lock()   # the cache of catalogue answers, apart from the cable
        self.tmp = tempfile.mkdtemp(prefix="elegant-")
        self.staged = {}
        self.meta = {}                 # token -> (title, author) of a staged book
        self.progress = ""             # what a long job is doing, for the page to show
        self.from_folder = {}          # token -> fingerprint of a book staged by a sync
        self.gone = {}                 # Kindle path -> name, books taken out of the folder
        self.lost = set()              # books still in the folder that have left the Kindle
        self.seen = time.monotonic()   # when a page last spoke to us
        self.home_of_app = HERE        # where an app update is written
        self.restart = False           # set once the app has updated itself
        os.makedirs(HOME, mode=0o700, exist_ok=True)

    # ---- small stores on this computer ----
    def _load(self, name):
        try:
            with open(os.path.join(HOME, name), encoding="utf-8") as f:
                return json.load(f)
        except (OSError, ValueError):
            return {}

    def _save(self, name, value):
        path = os.path.join(HOME, name)
        with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf-8") as f:
            json.dump(value, f)

    def _batch(self):
        return getattr(self.device, "batch", contextlib.nullcontext)()

    def note(self, text):
        """A line for ~/.elegant-reader/app.log, so that a stall can be seen afterwards."""
        print(time.strftime("%H:%M:%S"), text, file=sys.stderr, flush=True)

    def _need_device(self):
        if self.device is not self.cable and self.device.connect():
            return
        if self.cable.connect():
            self.device = self.cable
        elif not self._find_wifi():
            raise DeviceError("No Kindle found. Plug it in, unlock it, and quit OpenMTP. Or open Sync on it.")

    # ---- over Wi-Fi ----
    def _find_wifi(self):
        """The Kindle with its Sync screen open, if we have been told its code."""
        known = self._load("wifi.json")
        if not known.get("code"):
            return False
        port = int(os.environ.get("ER_SYNC_PORT") or SYNC_PORT)
        last = [known["host"]] if known.get("host") else []
        for hosts in (lambda: last, lambda: find_kindles(port)):      # where it was, then ask around
            for host in hosts():
                device = WifiDevice(host, known["code"], port)
                answered = device.connect()
                self.note(f"wifi: {host} answered" if answered else f"wifi: {host} did not answer ({device.why})")
                if answered:
                    self.device = device
                    self._save("wifi.json", {**known, "host": host})
                    return True
        return False

    def wifi(self, code="", host=""):
        known = self._load("wifi.json")
        if code:
            if not re.fullmatch(r"\d{6}", code):
                raise DeviceError("The code is the six digits on the Sync screen.")
            known = {"code": code, "host": host or known.get("host", "")}
            self._save("wifi.json", known)
        if not known.get("code"):
            return {"need_code": True}
        if not self._find_wifi():
            raise DeviceError("Not found. Open Sync on the Kindle, on the same Wi-Fi, and check the code.")
        return {}

    def _learn_code(self):
        """Over the cable the two agree on a code, so that Wi-Fi never has to ask for one."""
        if self.device is not self.cable or not self.device.entry(f"{APP}/wifi-sync"):
            return
        code = self._text(f"{DATA}/sync-code.txt").strip()
        if not re.fullmatch(r"\d{6}", code):
            code = f"{secrets.randbelow(10 ** 6):06d}"
            self._put_text(f"{DATA}/sync-code.txt", code)
        known = self._load("wifi.json")
        if known.get("code") != code:
            self._save("wifi.json", {**known, "code": code})

    def _text(self, path):
        local = os.path.join(self.tmp, "text")
        if not self.device.read(path, local):
            return ""
        with open(local, encoding="utf-8", errors="replace") as f:
            return f.read()

    def _put_text(self, path, text):
        if self._text(path) == text:
            return
        local = os.path.join(self.tmp, "text")
        with open(local, "w", encoding="utf-8") as f:
            f.write(text)
        self.device.write(local, path)

    # ---- reading ----
    def _books(self, folder="documents", depth=0):
        for e in self.device.listdir(folder):
            path = f"{folder}/{e['name']}"
            if e["name"].startswith("."):
                continue
            if e["dir"]:
                if depth < 4 and not e["name"].endswith(".sdr"):
                    yield from self._books(path, depth + 1)
            elif e["name"].lower().endswith(".epub"):
                yield path, e

    def state(self):
        began = time.monotonic()
        self.note("state: looking for the Kindle")
        self.progress = "Looking for your Kindle…"
        try:
            self._need_device()
            self.note(f"state: found, {'cable' if self.device is self.cable else 'wifi'}")
            self.progress = "Reading your Kindle…"
            with self._batch():
                shelf = self._state()
            self.note(f"state: {len(shelf['books'])} books in {time.monotonic() - began:.1f}s")
            return shelf
        finally:
            self.progress = ""

    def _state(self):
        self._learn_code()
        cache, books, present = self._load("books.json"), [], {}
        reading = self._reading()
        for path, e in self._books():
            key = f"{path}:{e['size']}"
            if key not in cache:           # fetch each book once to learn its title
                self.progress = f"Reading a new book: {e['name']}"
                local = os.path.join(self.tmp, "meta.epub")
                self.device.read(path, local)
                cache[key] = book_meta(local, e["name"])
            books.append({"path": path, "title": cache[key][0], "author": cache[key][1], "size": e["size"],
                          **reading.get(path, {})})
            present[key] = cache[key]
        self._save("books.json", present)       # only what is there now: an old name must not be found again
        size = self._text(f"{DATA}/size.txt").strip()
        shelf = {"books": sorted(books, key=lambda b: b["title"].lower()),
                "sections": parse_sections(self._text(f"{DATA}/sections.txt")),
                "authors": parse_authors(self._text(f"{DATA}/authors.txt")),
                "focus": [t for t in self._text(f"{DATA}/focus.txt").splitlines() if t],
                "size": int(size) if size.isdigit() else 22,
                "folder": self._load("sync.json").get("folder", ""),
                "installed": self._text(f"{APP}/VERSION").strip(),
                "app": self.app_version(),
                "reader": bool(self.device.entry(f"{APP}/elegant-reader")),
                "littre": bool(self.device.entry(f"{APP}/assets/littre.index")),
                "free": self.device.free(),
                "wifi": self.device is not self.cable,
                "backup": os.path.exists(os.path.join(HOME, "backup", "elegant-reader"))}
        self._save("shelf.json", shelf)         # what to show while the Kindle is away
        return shelf

    def _reading(self):
        return parse_reading(self._text(f"{DATA}/state.tsv"), self._text(f"{APP}/assets/stock-lines.txt"), time.time())

    def reading(self):
        """Only what reading changes, so that an open page can ask often."""
        self._need_device()
        with self._batch():
            return {"books": self._reading(),
                    "focus": [t for t in self._text(f"{DATA}/focus.txt").splitlines() if t]}

    def shelf(self):
        """The Kindle as it was last seen; {} if it never has been."""
        return self._load("shelf.json")

    # ---- changing ----
    def stage(self, name, data):
        name = safe_name(name)
        if not name.endswith(".epub"):
            raise DeviceError("Only EPUB books can be added.")
        token = secrets.token_hex(8)
        local = os.path.join(self.tmp, token)
        with open(local, "wb") as f:
            f.write(data)
        return self._stage_file(local, name, token)

    def _stage_file(self, local, name, token):
        if not zipfile.is_zipfile(local):
            raise DeviceError(f"{name} is not a readable EPUB.")
        if is_protected(local):
            raise DeviceError(f"{name} is copy-protected, so the reader cannot open it.")
        title, author = book_meta(local, name)
        self.staged[token] = (local, name)
        self.meta[token] = (title, author)
        return {"token": token, "title": title, "author": author, "file": name, "size": os.path.getsize(local)}

    def protected(self, seconds=2.0):
        """Paths of the copy-protected books found so far, and how many are still unexamined.
        Each is read once ever; a call stops after a moment so the cable is never held long."""
        self._need_device()
        known, found, out, left = self._load("protected.json"), {}, [], 0
        until = time.monotonic() + seconds
        try:
            with self._batch():
                for path, e in list(self._books()):
                    key = f"{path}:{e['size']}"
                    if key not in known:
                        if time.monotonic() > until:
                            left += 1
                            continue
                        local = os.path.join(self.tmp, "check")
                        if not self.device.read(path, local):
                            continue
                        known[key] = is_protected(local)
                        os.remove(local)
                    found[key] = known[key]
                    if known[key]:
                        out.append(path)
        finally:
            self._save("protected.json", {**known, **found})
        return {"paths": out, "left": left}

    def send(self, plan):
        self._need_device()
        with self._batch():
            try:
                return self._send(plan)
            finally:
                self.progress = ""

    def _send(self, plan):
        have = {path for path, _ in self._books()}
        cache, adds = self._load("books.json"), plan.get("add", [])
        try:
            for i, token in enumerate(adds):
                local, name = self.staged[token]
                self.progress = f"Sending {i + 1} of {len(adds)}: {self.meta[token][0]}"
                try:
                    size = os.path.getsize(local)
                except OSError:
                    raise DeviceError(f"{name} is no longer where it was. Sync again.")
                small = os.path.join(self.tmp, "small.epub")
                try:                      # the Kindle gets pictures its size; yours are untouched
                    if er_meta.shrink_pictures(local, small):
                        local, size = small, os.path.getsize(small)
                except Exception as e:    # a book that resists is sent as it is
                    self.note(f"pictures left as they were in {name}: {e}")
                self.device.write(local, f"documents/{name}")
                # we know its title already: no need to fetch it back off the Kindle to learn it
                cache[f"documents/{name}:{size}"] = list(self.meta[token])
        finally:
            self._save("books.json", cache)
        sync = self._load("sync.json")
        for path in plan.get("remove", []):
            if path in have:               # only books we listed can be deleted
                self.device.remove(path)
        if sync:
            named = _folder_names(sync)
            for path in plan.get("remove", []):
                name = named(path)
                print_ = sync["files"].pop(name, None)
                sync.get("alias", {}).pop(name, None)
                if self.gone.pop(path, None):         # it had already left the folder
                    continue
                # taken off in the app: the folder's copy goes too, unless it has changed since
                if plan.get("folder") and print_:
                    self._delete_copies(sync, name, print_)
                for source in _copies(sync["folder"], name):
                    sync.setdefault("skip", {})[name] = fingerprint(source)     # what stays is not sent again
            for token in plan.get("add", []):
                local, name = self.staged[token]
                if token in self.from_folder:
                    sync["files"][name] = self.from_folder.pop(token)
                else:                                # added by hand: the folder gets it too
                    self._keep_copy(sync, local, name)
            self._save("sync.json", sync)
        self.device.makedirs(DATA)
        if "sections" in plan:
            self._put_text(f"{DATA}/sections.txt", format_sections(plan["sections"]))
        if "focus" in plan:
            picked = [one_line(t) for t in plan["focus"] if one_line(t)][:4]
            if picked or self.device.entry(f"{DATA}/focus.txt"):
                self._put_text(f"{DATA}/focus.txt", "".join(f"{t}\n" for t in picked))
        if "authors" in plan:
            lines = "".join(f"{one_line(a)} | {one_line(w)}\n" for a, w in plan["authors"] if one_line(w))
            self._put_text(f"{DATA}/authors.txt", lines)
        if "size" in plan:
            size = min(30, max(18, int(plan["size"])))
            if size != 22 or self.device.entry(f"{DATA}/size.txt"):
                self._put_text(f"{DATA}/size.txt", f"{size}\n")
        return self.state()

    # ---- a folder kept in step ----
    def _keep_copy(self, sync, local, name):
        """A copy into the folder, never over a file that is already there."""
        folder = sync["folder"]
        if not os.path.isdir(folder) or _copies(folder, name):
            return False
        target = os.path.join(folder, name)
        try:
            shutil.copyfile(local, target + ".part")
            print_ = fingerprint(target + ".part")
            os.replace(target + ".part", target)
        except (OSError, zipfile.BadZipFile) as e:
            self.note(f"could not copy {name} into the folder: {e}")
            with contextlib.suppress(OSError):
                os.remove(target + ".part")
            return False
        sync["files"][name] = print_
        return True

    def _delete_copies(self, sync, name, print_=None):
        for source in _copies(sync["folder"], name):
            try:
                if print_ is None or fingerprint(source) == print_:
                    os.remove(source)
            except (OSError, zipfile.BadZipFile) as e:
                self.note(f"could not delete {source}: {e}")

    def keep(self, paths):
        """Books taken out of the folder, wanted after all: back they go."""
        self._need_device()
        sync = self._load("sync.json")
        for path in paths:
            name = self.gone.pop(path, None)
            if not name:
                continue
            sync["files"].pop(name, None)
            local = os.path.join(self.tmp, "home")
            if self.device.read(path, local):
                self._keep_copy(sync, local, name)
        self._save("sync.json", sync)
        return {}

    def lost_books(self, names, action):
        """Books that have left the Kindle: send them again, or delete them from the folder too."""
        sync = self._load("sync.json")
        for name in self.lost & set(names):
            sync["files"].pop(name, None)            # unrecorded, the next sync sends it
            sync.get("alias", {}).pop(name, None)
            sync.get("skip", {}).pop(name, None)
            if action == "delete":
                self._delete_copies(sync, name)
            self.lost.discard(name)
        self._save("sync.json", sync)
        return {}

    def set_folder(self, path):
        path = os.path.abspath(os.path.expanduser(path.strip()))
        if not os.path.isdir(path):
            raise DeviceError(f"There is no folder at {path}.")
        if path != self._load("sync.json").get("folder"):
            self._save("sync.json", {"folder": path, "files": {}})
        return {"folder": path}

    def choose_folder(self):
        """The Mac's own folder window; a browser page is not told where a folder is."""
        try:
            done = subprocess.run(["osascript", "-e", 'tell me to activate',
                                   "-e", 'POSIX path of (choose folder with prompt "Keep the Kindle in step with:")'],
                                  capture_output=True, text=True, timeout=600)
        except (OSError, subprocess.SubprocessError):
            raise DeviceError("The folder window could not be opened.")
        if done.returncode:                      # cancelled
            return {"folder": self._load("sync.json").get("folder", "")}
        return self.set_folder(done.stdout.rstrip("\n"))

    def sync(self):
        """Stages what the Kindle is missing and proposes removals. Changes nothing on the Kindle."""
        self._need_device()
        sync = self._load("sync.json")
        folder = sync.get("folder")
        if not folder or not os.path.isdir(folder):
            raise DeviceError(f"The folder {folder or ''} is not there. Is its drive connected?")
        found = {}
        for top, dirs, names in os.walk(folder):
            dirs[:] = sorted(d for d in dirs if not d.startswith("."))
            for n in sorted(names):
                if n.lower().endswith(".epub") and not n.startswith("."):
                    found.setdefault(safe_name(n), os.path.join(top, n))
        if not found and sync["files"]:           # a folder emptied all at once is more likely a mishap
            raise DeviceError("There are no EPUB books in that folder, so nothing was changed.")
        named, have, sizes = _folder_names(sync), {}, {}
        with self._batch():
            for path, e in self._books():
                have[named(path)] = path                  # as the folder knows them
                sizes[named(path)] = f"{path}:{e['size']}"
        files, seen, add, skipped = sync["files"], sync.get("seen", {}), [], []
        alias, titles = sync.setdefault("alias", {}), self._load("books.json")
        now_seen, self.lost = {}, set()
        if "seen" not in sync:                  # 0.10 recorded another kind of fingerprint: trust the names
            files = sync["files"] = dict.fromkeys(files)
        for i, (name, source) in enumerate(found.items()):
            self.progress = f"Comparing {i + 1} of {len(found)}"
            try:
                info = os.stat(source)
                last = seen.get(source)
                if last and last[:2] == [info.st_size, info.st_mtime_ns]:
                    print_ = last[2]                 # untouched since last time: don't even open it
                else:
                    print_ = fingerprint(source)
                now_seen[source] = [info.st_size, info.st_mtime_ns, print_]
                # Compare with what was last sent, not with the Kindle: a cleaned-up title
                # makes the Kindle's copy differ, and it must not be overwritten for that.
                if name not in have and sync.get("skip", {}).get(name) == print_:
                    continue
                if name in have:
                    if name not in files:
                        on_kindle = titles.get(sizes[name])
                        if on_kindle and on_kindle[0].casefold() != book_meta(source, name)[0].casefold():
                            skipped.append(f"{name} is a different book on each side. Neither was touched.")
                            continue
                    if files.get(name) in (None, print_):
                        files[name] = print_
                        continue
                elif name in files:
                    if files[name] in (None, print_):     # unchanged here, but the Kindle has lost it
                        self.lost.add(name)
                        continue
                else:
                    old = next((o for o, p in files.items() if p == print_ and o not in found and o in have), None)
                    if old:                               # renamed: the Kindle's file, and your place in it, stay
                        alias[name] = safe_name(have[old])
                        have[name] = have.pop(old)
                        files[name] = files.pop(old)
                        alias.pop(old, None)
                        continue
                token = secrets.token_hex(8)
                book = self._stage_file(source, name, token)     # read where it is, not copied
                self.from_folder[token] = print_
                add.append(book)
            except (OSError, zipfile.BadZipFile) as e:
                skipped.append(f"{name} is not a readable EPUB." if isinstance(e, zipfile.BadZipFile) else str(e))
            except DeviceError as e:
                skipped.append(str(e))
        sync["seen"] = now_seen
        # what only the Kindle has comes home to the folder
        only = [n for n in have if n not in found and n not in files]
        copied = 0
        for i, name in enumerate(only):
            self.progress = f"Copying into the folder, {i + 1} of {len(only)}"
            local = os.path.join(self.tmp, "home")
            try:
                if self.device.read(have[name], local):
                    if self._keep_copy(sync, local, name):
                        copied += 1
                        found[name] = None            # there now: not one that has left the folder
            except (OSError, DeviceError) as e:
                skipped.append(str(e))
                break
        self.progress = ""
        self.gone = {have[n]: n for n in files if n not in found and n in have}
        for name in [n for n in files if n not in found and n not in have]:
            del files[name]
            alias.pop(name, None)
        self._save("sync.json", sync)
        return {"add": add, "remove": sorted(self.gone), "lost": sorted(self.lost), "skipped": skipped, "copied": copied}

    # ---- titles and authors ----
    def lookup(self, path):
        """What Open Library calls the book at path (as state() listed it). Asked once per title
        and author, then remembered; a failure to reach it is not remembered."""
        for key, (title, author) in self._load("books.json").items():
            if key.rpartition(":")[0] == path:
                asked = f"{title}\n{author}"
                with self.answers:
                    known = self._load("lookups.json")
                if asked not in known:
                    try:
                        match = er_meta.lookup(title, author)
                    except er_meta.LookupFailed as e:
                        raise DeviceError(str(e))
                    with self.answers:
                        known = self._load("lookups.json")
                        known[asked] = match
                        self._save("lookups.json", known)
                return {"match": known[asked]}
        raise DeviceError("That book is no longer on the Kindle.")

    def dismiss(self, title, author):
        """"Don't ask again": remember that this book keeps its name."""
        with self.answers:
            known = self._load("lookups.json")
            known[f"{title}\n{author}"] = None
            self._save("lookups.json", known)
        return {}

    def retitle(self, changes):
        """Writes new titles and authors into the books, and carries sections and author lines along."""
        state = self.state()
        version = tuple(int(n) for n in re.findall(r"\d+", state["installed"])[:2])
        if state["reader"] and version < (0, 8):
            raise DeviceError("Install reader version 0.8 first, or it will keep showing the old names.")
        books = {b["path"]: b for b in state["books"]}
        titles, authors, done, failed = {}, {}, [], []
        originals = os.path.join(HOME, "originals")
        os.makedirs(originals, exist_ok=True)
        for change in changes:
            book = books.get(change["path"])
            title, author = one_line(change["title"]), one_line(change["author"])
            if not book or not title or not author:
                continue
            path, name = book["path"], posixpath.basename(book["path"])
            old, new = os.path.join(self.tmp, "old.epub"), os.path.join(self.tmp, "new.epub")
            try:
                if not self.device.read(path, old):
                    raise ValueError("it could not be read")
                keep = os.path.join(originals, hashlib.sha256(path.encode()).hexdigest()[:8] + "-" + safe_name(name))
                if not os.path.exists(keep):         # the first original is the one worth having
                    shutil.copyfile(old, keep)
                er_meta.rewrite_epub(old, new, title, author)
                if book_meta(new, name) != (title, author):
                    raise ValueError("its details could not be changed")
                try:
                    self.device.write(new, path)
                except DeviceError:
                    self.device.write(old, path)     # put the book back
                    raise
            except (ValueError, KeyError, StopIteration, UnicodeError, zipfile.BadZipFile, ET.ParseError) as e:
                failed.append(f"{book['title']}: {e}")
                continue
            done.append(path)
            self._retitle_copy(path, title, author)
            self._renamed(path, os.path.getsize(new), title, author)
            if title != book["title"]:
                titles[book["title"]] = title
            if author != book["author"]:
                authors[book["author"]] = author
            self._carry(path, titles, authors)
        out = self.state()
        out.update(changed=len(done), failed=failed)
        return out

    def _retitle_copy(self, path, title, author):
        """The folder's copy takes the new name too, if it is still the book we recorded."""
        sync = self._load("sync.json")
        if not sync.get("folder"):
            return
        name = _folder_names(sync)(path)
        for source in _copies(sync["folder"], name):
            try:
                if fingerprint(source) != sync["files"].get(name):
                    continue
                er_meta.rewrite_epub(source, source + ".part", title, author)
                os.replace(source + ".part", source)
                sync["files"][name] = fingerprint(source)
            except (OSError, ValueError, KeyError, StopIteration, UnicodeError, zipfile.BadZipFile, ET.ParseError) as e:
                self.note(f"the folder copy of {name} keeps its old name: {e}")
                with contextlib.suppress(OSError):
                    os.remove(source + ".part")
        self._save("sync.json", sync)

    def _renamed(self, path, size, title, author):
        """A rewritten book can keep its size to the byte, so its size cannot tell us of the new
        name: note it here. And you chose that name, so the catalogue is not asked about it."""
        cache = {k: v for k, v in self._load("books.json").items() if k.rpartition(":")[0] != path}
        cache[f"{path}:{size}"] = [title, author]
        self._save("books.json", cache)
        self.dismiss(title, author)

    def _carry(self, path, titles, authors):
        """Run after each book, so a pulled cable leaves nothing behind."""
        self.device.makedirs(DATA)
        relative = path.partition("/")[2]
        marked = self._text(f"{DATA}/retitled.txt").splitlines()
        if relative not in marked:                   # tells the reader to read this book's name again
            self._put_text(f"{DATA}/retitled.txt", "".join(f"{m}\n" for m in marked + [relative]))
        sections = parse_sections(self._text(f"{DATA}/sections.txt"))
        if any(t in titles for s in sections for t in s["titles"]):
            for s in sections:
                s["titles"] = [titles.get(t, t) for t in s["titles"]]
            self._put_text(f"{DATA}/sections.txt", format_sections(sections))
        focus = self._text(f"{DATA}/focus.txt").splitlines()
        if any(t in titles for t in focus):
            self._put_text(f"{DATA}/focus.txt", "".join(f"{titles.get(t, t)}\n" for t in focus))
        lines = parse_authors(self._text(f"{DATA}/authors.txt"))
        if any(name in authors for name, _ in lines):
            merged = {}
            for name, words in lines:
                merged.setdefault(authors.get(name, name), words)
            self._put_text(f"{DATA}/authors.txt", "".join(f"{n} | {w}\n" for n, w in merged.items()))

    # ---- updates ----
    def token(self):
        saved = self._load("github.json").get("token")
        if saved:
            return saved
        gh = shutil.which("gh") or next((p for p in ("/opt/homebrew/bin/gh", "/usr/local/bin/gh")
                                         if os.path.exists(p)), None)
        if gh:
            r = subprocess.run([gh, "auth", "token"], capture_output=True, text=True)
            if r.returncode == 0:
                return r.stdout.strip()
        return None

    def set_token(self, token):
        self._save("github.json", {"token": token.strip()})

    def _release(self):
        """Where the newest release is, named by its commit. The file host keeps copies of "main"
        for minutes, so asking it by that name can mix an old release with a new one."""
        if API:
            return API
        newest = "main"
        with contextlib.suppress(OSError):
            with urllib.request.urlopen(REFS, timeout=30) as r:
                newest = newest_commit(r.read()) or newest
        return f"https://raw.githubusercontent.com/{REPO}/{newest}/release"

    def _fetch(self, path, release):
        url = f"{release}/{urllib.parse.quote(path)}"
        headers = {"Accept": "application/vnd.github.raw+json", "User-Agent": "elegant-reader-companion"}
        token = None
        while True:                      # a public repository needs no token; a private one gets a second go
            if token:
                headers["Authorization"] = f"Bearer {token}"
            try:
                with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=60) as r:
                    return r.read()
            except urllib.error.HTTPError as e:
                if e.code in (401, 403, 404) and not token:
                    token = self.token()
                    if token:
                        continue
                if e.code in (401, 403, 404):
                    raise DeviceError("GitHub would not show the updates. Sign in below, or drop in elegant-reader.zip.")
                raise DeviceError(f"GitHub answered with an error ({e.code}).")
            except urllib.error.URLError as e:
                raise DeviceError(f"Could not reach GitHub: {e.reason}")

    def latest(self, release=None):
        return json.loads(self._fetch("manifest.json", release or self._release()))

    def update(self):
        self._need_device()
        release = self._release()                  # one release for the list and every file in it
        manifest = self.latest(release)
        files = {}
        for path, digest in manifest["files"].items():
            data = self._fetch(path, release)
            if hashlib.sha256(data).hexdigest() != digest:
                raise DeviceError("A downloaded file was damaged. Nothing was changed; try again.")
            files[path] = data
        return self._install(files)

    def app_version(self):
        for folder in (self.home_of_app, os.path.join(self.home_of_app, "..")):     # the app, or a checkout
            with contextlib.suppress(OSError):
                return _read(os.path.join(folder, "VERSION")).decode().strip()
        return ""

    def app_is_behind(self, manifest):
        for name, digest in manifest.get("app", {}).items():
            if name in APP_FILES:
                try:
                    if hashlib.sha256(_read(os.path.join(self.home_of_app, name))).hexdigest() != digest:
                        return True
                except OSError:
                    return True
        return False

    def update_app(self):
        """Replaces the app's own files with the repository's. All are fetched, checked and
        tried first, so a bad download leaves the app as it was."""
        release = self._release()
        wanted = self.latest(release).get("app", {})
        if not wanted or set(wanted) - set(APP_FILES):
            raise DeviceError("That release has no app update this version understands.")
        fresh = tempfile.mkdtemp(dir=self.tmp)
        for name in APP_FILES:                      # start from what we have
            with contextlib.suppress(OSError):
                shutil.copyfile(os.path.join(self.home_of_app, name), os.path.join(fresh, name))
        for name, digest in wanted.items():
            data = self._fetch(f"app/{name}", release)
            if hashlib.sha256(data).hexdigest() != digest:
                raise DeviceError("A downloaded file was damaged. Nothing was changed; try again.")
            with open(os.path.join(fresh, name), "wb") as f:
                f.write(data)
        trial = subprocess.run([sys.executable, "-B", "-c", "import er_app"], cwd=fresh, capture_output=True)
        if trial.returncode:
            raise DeviceError("The new version does not start on this Mac. Nothing was changed.")
        for name in wanted:
            target = os.path.join(self.home_of_app, name)
            shutil.copyfile(os.path.join(fresh, name), target + ".new")
            os.replace(target + ".new", target)
        bundle = os.path.dirname(os.path.dirname(self.home_of_app))
        if bundle.endswith(".app"):           # or the Mac goes on showing the old icon
            with contextlib.suppress(OSError):
                os.utime(bundle)
        self.restart = True
        return {}

    def update_zip(self, data):
        self._need_device()
        try:
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                files = {n: z.read(n) for n in z.namelist() if not n.endswith("/")}
        except zipfile.BadZipFile:
            raise DeviceError("That is not a zip file.")
        if f"{APP}/elegant-reader" not in files:
            raise DeviceError("That zip is not an Elegant Reader package.")
        return self._install(files)

    def _install(self, files):
        for path in files:      # an update may only write where the reader lives
            clean = posixpath.normpath(path)
            if clean != path or not (path.startswith(APP + "/") or path == "documents/elegant-reader.sh"):
                raise DeviceError(f"The update tries to write to {path}. Nothing was changed.")
        backup = os.path.join(HOME, "backup")
        changed = []
        # the version last, as the Kindle's own updater has it: a half-done update must still look old
        for path, data in sorted(files.items(), key=lambda f: posixpath.basename(f[0]) == "VERSION"):
            local = os.path.join(self.tmp, "new")
            old = os.path.join(self.tmp, "old")
            had = self.device.read(path, old)
            if had and _read(old) == data:
                continue
            if had and path == f"{APP}/elegant-reader":
                os.makedirs(backup, exist_ok=True)
                shutil.copyfile(old, os.path.join(backup, "elegant-reader"))
            with open(local, "wb") as f:
                f.write(data)
            try:
                self.device.write(local, path)
            except DeviceError:
                if had:
                    self.device.write(old, path)      # put back what was there
                raise
            changed.append(path)
        return {"changed": len(changed)}

    # ---- add-ons ----
    def _get(self, url):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "elegant-reader-companion"})
            with urllib.request.urlopen(request, timeout=120) as r:
                return r.read()
        except OSError as e:
            raise DeviceError(f"Could not download the dictionary: {e}")

    def _littre_sources(self):
        damaged = DeviceError("The download was not what was expected. Nothing was changed; try again.")
        self.progress = "Downloading the Littré (35 MB)…"
        try:
            with zipfile.ZipFile(io.BytesIO(self._get(LITTRE_XML))) as z:
                xml = [z.read(n) for n in sorted(z.namelist()) if n.endswith(".xml")]
        except zipfile.BadZipFile:
            raise damaged
        wheel = self._get(LEXIQUE)
        if hashlib.sha256(b"".join(xml)).hexdigest() != LITTRE_XML_SUM or hashlib.sha256(wheel).hexdigest() != LEXIQUE_SUM:
            raise damaged
        with zipfile.ZipFile(io.BytesIO(wheel)) as z:
            return xml, z.read("pylexique/Lexique383/Lexique383.txt")

    def add_littre(self):
        self._need_device()
        try:
            xml, lexique = self._littre_sources()
            self.progress = "Making the dictionary…"
            files = er_meta.build_littre(xml, lexique)
            if sum(map(len, files.values())) + (10 << 20) > self.device.free():
                raise DeviceError("There is not room for the Littré on the Kindle.")
            self.device.remove(f"{APP}/assets/littre.index")
            for name in LITTRE_FILES:
                self.progress = f"Sending the Littré: {LITTRE_FILES.index(name) + 1} of {len(LITTRE_FILES)}"
                local = os.path.join(self.tmp, name)
                with open(local, "wb") as f:
                    f.write(files[name])
                self.device.write(local, f"{APP}/assets/{name}")
                os.remove(local)
            return {}
        finally:
            self.progress = ""

    def remove_littre(self):
        self._need_device()
        for name in reversed(LITTRE_FILES):
            self.device.remove(f"{APP}/assets/{name}")
        return {}

    def rollback(self):
        self._need_device()
        old = os.path.join(HOME, "backup", "elegant-reader")
        if not os.path.exists(old):
            raise DeviceError("There is no earlier version saved.")
        self.device.write(old, f"{APP}/elegant-reader")
        self.device.remove(f"{APP}/VERSION")
        return {"changed": 1}


def make_server(companion, key, port=0):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def reply(self, code, body, kind="application/json"):
            data = body if isinstance(body, bytes) else json.dumps(body).encode()
            self.send_response(code)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(data)

        def handle_any(self, method):
            host = f"127.0.0.1:{self.server.server_address[1]}"
            url = urllib.parse.urlparse(self.path)
            if self.headers.get("Host") != host:      # stops other web sites reaching us by name tricks
                return self.reply(403, {"error": "forbidden"})
            if method == "GET" and url.path == "/":
                with open(os.path.join(HERE, "index.html"), "rb") as f:
                    return self.reply(200, f.read(), "text/html; charset=utf-8")
            if method == "GET" and url.path[:7] == "/fonts/" and url.path[7:] in FONTS:
                for folder in (HERE, os.path.join(HERE, "..", "assets", "fonts")):    # the app, or a checkout
                    with contextlib.suppress(OSError):
                        return self.reply(200, _read(os.path.join(folder, url.path[7:])), "font/ttf")
            if not secrets.compare_digest(self.headers.get("X-Key", ""), key):
                return self.reply(403, {"error": "forbidden"})
            companion.seen = time.monotonic()
            if method == "POST" and url.path == "/api/quit":
                if companion.lock.locked():
                    return self.reply(409, {"error": "Wait for the current job to finish."})
                self.reply(200, {})
                return threading.Thread(target=self.server.shutdown).start()
            if method == "GET" and url.path == "/api/progress":     # answered while a job runs
                return self.reply(200, {"progress": companion.progress})
            body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
            query = urllib.parse.parse_qs(url.query)
            try:
                route = (method, url.path)
                if route == ("GET", "/api/shelf"):
                    return self.reply(200, companion.shelf())
                if route == ("GET", "/api/lookup"):     # only the catalogue: never waits for the cable
                    return self.reply(200, companion.lookup(query["path"][0]))
                if route == ("POST", "/api/dismiss"):
                    return self.reply(200, companion.dismiss(**json.loads(body)))
                if route == ("GET", "/api/latest"):     # GitHub, not the Kindle: never waits for it
                    out = companion.latest()
                    out["app_behind"] = companion.app_is_behind(out)
                    return self.reply(200, out)
                if route == ("POST", "/api/stage"):     # reading a file from the Mac: never waits for a send
                    return self.reply(200, companion.stage(query["name"][0], body))
                if route == ("POST", "/api/duplicates"):
                    return self.reply(200, {"groups": er_meta.duplicates(json.loads(body)["books"])})
                with companion.lock:
                    if route == ("GET", "/api/state"):
                        out = companion.state()
                    elif route == ("GET", "/api/reading"):
                        out = companion.reading()
                    elif route == ("POST", "/api/send"):
                        out = companion.send(json.loads(body))
                    elif route == ("POST", "/api/protected"):
                        out = companion.protected()
                    elif route == ("POST", "/api/folder"):
                        out = companion.set_folder(json.loads(body)["path"])
                    elif route == ("POST", "/api/folder/choose"):
                        out = companion.choose_folder()
                    elif route == ("POST", "/api/keep"):
                        out = companion.keep(json.loads(body)["paths"])
                    elif route == ("POST", "/api/lost"):
                        plan = json.loads(body)
                        out = companion.lost_books(plan["names"], plan["action"])
                    elif route == ("POST", "/api/sync"):
                        out = companion.sync()
                    elif route == ("POST", "/api/retitle"):
                        out = companion.retitle(json.loads(body))
                    elif route == ("POST", "/api/update"):
                        out = companion.update()
                    elif route == ("POST", "/api/update-app"):
                        out = companion.update_app()
                    elif route == ("POST", "/api/update-zip"):
                        out = companion.update_zip(body)
                    elif route == ("POST", "/api/wifi"):
                        out = companion.wifi(**json.loads(body))
                    elif route == ("POST", "/api/littre"):
                        out = companion.add_littre() if json.loads(body)["add"] else companion.remove_littre()
                    elif route == ("POST", "/api/rollback"):
                        out = companion.rollback()
                    elif route == ("POST", "/api/token"):
                        companion.set_token(json.loads(body)["token"])
                        out = {}
                    else:
                        return self.reply(404, {"error": "not found"})
                self.reply(200, out)
                if companion.restart:           # answered first; main() then starts the new code
                    threading.Thread(target=self.server.shutdown).start()
            except DeviceError as e:
                self.reply(409, {"error": str(e)})
            except Exception as e:                    # show it in the page rather than hang
                self.reply(500, {"error": f"Something went wrong: {e}"})

        def do_GET(self):
            self.handle_any("GET")

        def do_POST(self):
            self.handle_any("POST")

    return ThreadingHTTPServer(("127.0.0.1", port), Handler)


IDLE = 15 * 60          # the app has no window: it leaves once no page has spoken for this long


def alert(message):
    """Say why it did not start: an app has no terminal to print in."""
    subprocess.run(["osascript", "-e", "on run argv", "-e", "tell me to activate",
                    "-e", 'display alert "Elegant Reader" message (item 1 of argv)', "-e", "end run", message])


def running():
    """The address of a server already up, or None."""
    try:
        with open(os.path.join(HOME, "running.json"), encoding="utf-8") as f:
            url, key = json.load(f)["url"].split("#")
        request = urllib.request.Request(url + "api/progress", headers={"X-Key": key})
        urllib.request.urlopen(request, timeout=3).close()
        return f"{url}#{key}"
    except (OSError, ValueError, KeyError):
        return None


def quit_when_idle(companion, server):
    while time.monotonic() - companion.seen < IDLE or companion.lock.locked():
        time.sleep(10)
    server.shutdown()


def main():
    app = bool(os.environ.get("ER_APP"))
    browser = not os.environ.get("ER_NO_BROWSER")
    if app and (url := running()):
        if browser:
            webbrowser.open(url)
        return
    try:
        companion = Companion(open_device())
    except DeviceError as e:
        if app:
            alert(str(e))
        sys.exit(str(e))
    # after an update the new code takes over the same address, so the open page carries on
    again = os.environ.pop("ER_RESTART", "")
    port, key = again.split(":", 1) if again else (0, secrets.token_urlsafe(24))
    server = make_server(companion, key, int(port))
    browser = browser and not again
    url = f"http://127.0.0.1:{server.server_address[1]}/#{key}"
    note = os.path.join(HOME, "running.json")
    if app:
        with open(os.open(note, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f:
            json.dump({"url": url}, f)
        threading.Thread(target=quit_when_idle, args=(companion, server), daemon=True).start()
    print("Elegant Reader is open in your browser. Leave this window open; press Ctrl-C to quit.")
    print(url)
    if browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        if app:
            with contextlib.suppress(OSError):
                os.remove(note)
        companion.device.close()
        shutil.rmtree(companion.tmp, ignore_errors=True)
    if companion.restart:
        os.environ["ER_RESTART"] = f"{server.server_address[1]}:{key}"
        server.server_close()
        os.execv(sys.executable, [sys.executable, "-B", os.path.join(HERE, "er_app.py")])


if __name__ == "__main__":
    main()
