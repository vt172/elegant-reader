"""Titles and authors: looked up in Open Library, then written into the EPUB itself."""
import difflib
import json
import os
import posixpath
import re
import time
import unicodedata
import urllib.error
import urllib.parse
import urllib.request
import zipfile
import xml.etree.ElementTree as ET
from xml.sax.saxutils import escape

SEARCH = os.environ.get("ER_OL") or "https://openlibrary.org/search.json"
SMALL = {"a", "an", "and", "as", "at", "but", "by", "for", "from", "in", "nor", "of", "on", "or", "the", "to", "with"}


class LookupFailed(Exception):
    pass


# ---- the question ----
# "Series, Book 2: Name" or "Name (Series, Book 2)": the same titles the reader shortens
_MARK = re.compile(r"(^|[ (\[,:-]|(?=#))(volume|vol\.|vol|book|tome|part|no\.|#) *(\d{1,3}|[ivxl]+)(?![a-z0-9])", re.I)


def series_of(title):
    """(series, number, own title) if the title says it is a volume of one, else None."""
    for m in _MARK.finditer(title):
        rest, mark = title[m.end():], m.start(2)
        series, own = title[:mark].strip(" ,:-"), ""
        if re.fullmatch(r"[)\]] *", rest):
            at = max(title.rfind("(", 0, mark), title.rfind("[", 0, mark))
            if at >= 0:
                own, series = title[:at].rstrip(" ,:-"), title[at + 1:mark].strip(" ,:-")
        else:
            found = re.match(r"[)\]]? *(?:: *|[,.-] +|[\u2013\u2014] *)(.+)$", rest)
            own = found[1] if found else ""
        if own:
            return series, m[3], own
    return None


def tidy(title, author):
    """What to ask for: without download-site debris, series notes or subtitles."""
    parts = [p.strip() for p in title.split(" -- ")]
    title = parts[0]
    if author in ("", "Unknown") and len(parts) > 1:
        author = parts[1]
    volume = series_of(title)
    if volume:
        title = volume[2]                            # ask for the book itself, not its series
    title = re.sub(r"\([^)]*\)|\[[^\]]*\]", " ", title.replace("_", " "))
    title = re.split(r"\s*[:;]\s+|\s+[-–—]\s+", title)[0]
    if author == "Unknown":
        author = ""
    author = re.sub(r"\([^)]*\)|\[[^\]]*\]", " ", author.split(";")[0])
    if author.count(",") == 1:                       # "Foster, Jeff"
        last, first = author.split(",")
        author = f"{first} {last}"
    return " ".join(title.split()), " ".join(author.split())


def _fold(text):
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode()
    return " ".join(re.findall(r"[a-z0-9]+", text.lower()))


def _surname(name):
    words = _fold(name).split()
    return words[-1] if words else ""


def title_case(title):
    """Libraries often write 'The laws of human nature'; give it its capitals."""
    words = title.split()
    plain = [w for w in words[1:] if w.lower() not in SMALL and w[0].isalpha()]
    if not plain or sum(w[0].islower() for w in plain) * 2 <= len(plain):
        return title
    return " ".join(w if i and w.lower() in SMALL else w[0].upper() + w[1:] for i, w in enumerate(words))


def fetch(params):
    url = SEARCH + "?" + urllib.parse.urlencode(params)
    request = urllib.request.Request(url, headers={"User-Agent": "elegant-reader"})
    for attempt in (1, 2, 3):          # it sometimes drops a connection; ask again
        try:
            with urllib.request.urlopen(request, timeout=30) as r:
                return json.load(r)
        except (urllib.error.URLError, OSError, ValueError) as e:
            if attempt == 3:
                raise LookupFailed(f"Could not reach Open Library ({getattr(e, 'reason', e)}).")
            time.sleep(attempt)


def lookup(title, author, get=fetch):
    """The best match as {title, author, sure}, or None. Only title and author are sent."""
    want, who = tidy(title, author)
    if not want:
        return None
    fields = {"fields": "title,author_name,edition_count,series_name,series_position", "limit": 10}
    docs = get({"title": want, **({"author": who} if who else {}), **fields}).get("docs") or []
    if not docs:
        docs = get({"q": f"{want} {who}".strip(), **fields}).get("docs") or []
    best = None
    for d in docs:
        found = re.split(r"\s*:\s+", str(d.get("title") or ""))[0].strip()
        names = [n for n in d.get("author_name") or [] if n]
        if not found or not names:
            continue
        alike = difflib.SequenceMatcher(None, _fold(want), _fold(found)).ratio()
        same = next((n for n in names if who and _surname(n) == _surname(who)), None)
        if alike < 0.6 or (who and not same):
            continue
        rank = (round(alike, 2), d.get("edition_count") or 0)
        if not best or rank > best[0]:
            best = (rank, {"title": title_case(found), "author": same or names[0],
                           "sure": bool(who) and alike >= 0.9}, d)
    if not best:
        return None
    match, doc = best[1], best[2]
    # which series, and which volume of it: the catalogue's word, else what the title already said
    names, places = doc.get("series_name") or [], doc.get("series_position") or []
    old = series_of(title)
    if names and places and str(places[0]).isdigit():
        match["title"] = f"{names[0]}, Book {places[0]}: {match['title']}"
    elif old and old[0]:
        match["title"] = f"{old[0]}, Book {old[1]}: {match['title']}"
    return match


# ---- the book ----
def _opf_name(z):
    box = ET.fromstring(z.read("META-INF/container.xml"))
    return next(e.get("full-path") for e in box.iter() if e.tag.endswith("rootfile"))


def _set(meta, tag, value):
    """Replaces the text of the first <dc:tag>, or adds one; the rest is left byte for byte."""
    value = escape(value)
    found = re.search(rf"<((?:[\w-]+:)?{tag})((?:\s[^<>]*?)?)(?:/>|>.*?</\1>)", meta, re.S)
    if not found:
        return f'{meta}<dc:{tag} xmlns:dc="http://purl.org/dc/elements/1.1/">{value}</dc:{tag}>'
    name, attrs = found.group(1), found.group(2)
    attrs = re.sub(r"""\s+(?:[\w-]+:)?file-as\s*=\s*("[^"]*"|'[^']*')""", "", attrs)   # it would be stale
    return meta[:found.start()] + f"<{name}{attrs}>{value}</{name}>" + meta[found.end():]


def rewrite_opf(data, title, author):
    encoding = "utf-16" if data[:2] in (b"\xff\xfe", b"\xfe\xff") else "utf-8"
    text = data.decode(encoding)
    block = re.search(r"(<((?:[\w-]+:)?metadata)\b[^>]*>)(.*?)(</\2\s*>)", text, re.S)
    if not block:
        raise ValueError("no metadata block")
    meta = _set(_set(block.group(3), "title", title), "creator", author)
    out = text[:block.start(3)] + meta + text[block.end(3):]
    ET.fromstring(out.encode(encoding))              # it must still be XML
    return out.encode(encoding)


def rewrite_epub(source, target, title, author):
    with zipfile.ZipFile(source) as old, zipfile.ZipFile(target, "w") as new:
        opf = posixpath.normpath(_opf_name(old))
        infos = old.infolist()
        infos.sort(key=lambda i: i.filename != "mimetype")          # it has to come first, unpacked
        for info in infos:
            data = old.read(info)
            if posixpath.normpath(info.filename) == opf:
                data = rewrite_opf(data, title, author)
            if info.filename == "mimetype":
                info.compress_type = zipfile.ZIP_STORED
            new.writestr(info, data)
    with zipfile.ZipFile(target) as z:
        if z.testzip():
            raise ValueError("the new file is damaged")


# ---- the same book twice ----
def _parts(title):
    """(main title, subtitle, numbers): what two copies of one book have in common."""
    volume = series_of(title)
    if volume:
        title = volume[2]                                       # in a series or not, it is the same book
    t = re.sub(r"[\(\[][^\)\]\d]*[\)\]]", " ", title.casefold())     # "(Penguin Classics)", not "(Vol. 2)"
    main, _, sub = t.partition(":")
    clean = lambda s: " ".join(re.sub(r"[\W_]+", " ", s).split())
    return re.sub(r"^(the|a|an) ", "", clean(main)), clean(sub), tuple(re.findall(r"\d+", t))


def _same_author(a, b):
    def names(s):
        if s.count(",") == 1:                                   # "Bradshaw, John"
            s = " ".join(reversed(s.split(",")))
        return re.sub(r"[\W_]+", " ", s.casefold()).split()
    x, y = names(a), names(b)
    if not x or not y or "unknown" in x + y:
        return True                                             # a nameless copy still matches by title
    return x[-1] == y[-1] and x[0][0] == y[0][0]                # "J. Bradshaw" is "John Bradshaw"


def same_book(a, b):
    (m, s, n), (m2, s2, n2) = _parts(a["title"]), _parts(b["title"])
    return bool(m) and m == m2 and n == n2 and (s == s2 or not s or not s2) and _same_author(a["author"], b["author"])


def duplicates(books):
    """Groups of books that seem to be one book; the copy to keep (the largest file) comes first."""
    groups = []
    for book in books:
        for group in groups:
            if all(same_book(book, other) for other in group):
                group.append(book)
                break
        else:
            groups.append([book])
    return [sorted(g, key=lambda b: -b.get("size", 0)) for g in groups if len(g) > 1]
