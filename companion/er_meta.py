"""Titles and authors: looked up in Open Library, then written into the EPUB itself."""
import difflib
import json
import os
import shutil
import subprocess
import tempfile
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


# ---- pictures no bigger than the screen ----
SCREEN = (1072, 1448)


def picture_size(data):
    """Width and height of a PNG or JPEG, from its header; None for anything else."""
    if data[:8] == b"\x89PNG\r\n\x1a\n" and len(data) >= 24:
        return int.from_bytes(data[16:20], "big"), int.from_bytes(data[20:24], "big")
    if data[:2] != b"\xff\xd8":
        return None
    at = 2
    while at + 9 < len(data) and data[at] == 0xFF:
        kind = data[at + 1]
        if 0xC0 <= kind <= 0xCF and kind not in (0xC4, 0xC8, 0xCC):
            return int.from_bytes(data[at + 7:at + 9], "big"), int.from_bytes(data[at + 5:at + 7], "big")
        at += 2 + int.from_bytes(data[at + 2:at + 4], "big")
    return None


def _sips(data, suffix, longest):
    """The Mac's own image tool; None where there is none."""
    if not shutil.which("sips"):
        return None
    with tempfile.TemporaryDirectory() as d:
        source, target = os.path.join(d, "in" + suffix), os.path.join(d, "out" + suffix)
        with open(source, "wb") as f:
            f.write(data)
        done = subprocess.run(["sips", "-Z", str(longest), source, "--out", target], capture_output=True, timeout=60)
        if done.returncode or not os.path.exists(target):
            return None
        with open(target, "rb") as f:
            return f.read()


def shrink_pictures(source, target, resize=_sips):
    """A copy of the book whose pictures fit the screen. False, and no copy, if none needed it."""
    smaller = {}
    with zipfile.ZipFile(source) as old:
        for info in old.infolist():
            suffix = posixpath.splitext(info.filename)[1].lower()
            if suffix not in (".jpg", ".jpeg", ".png"):
                continue
            data = old.read(info)
            size = picture_size(data)
            if not size or (size[0] <= SCREEN[0] and size[1] <= SCREEN[1]):
                continue
            scale = min(SCREEN[0] / size[0], SCREEN[1] / size[1])
            new = resize(data, suffix, round(max(size) * scale))
            if new and len(new) < len(data):
                smaller[info.filename] = new
        if not smaller:
            return False
        with zipfile.ZipFile(target, "w") as out:
            infos = sorted(old.infolist(), key=lambda i: i.filename != "mimetype")
            for info in infos:
                out.writestr(info, smaller.get(info.filename) or old.read(info))
    return True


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


# ---- the Littré add-on: XMLittré and the word forms of Lexique383, made into what the reader looks up ----
def _flat(text):
    """One line, with the hard spaces French puts inside its punctuation."""
    text = " ".join(text.split())
    return re.sub(r" ([;:!?»])", "\u00a0\\1", text).replace("« ", "«\u00a0")


def _own_text(e):
    out = [e.text or ""]
    for c in e:
        if c.tag not in ("cit", "indent", "variante", "rubrique"):
            out.append("".join(c.itertext()))
        out.append(c.tail or "")
    return _flat("".join(out))


def _senses(e, number, author, out):
    """This sense and those under it, each a paragraph; one quotation for each numbered sense."""
    own = _own_text(e)
    if own:
        out.append(number + own)
    quote = e.find("cit") if e.find("cit") is not None else e.find(".//cit")
    if e.tag == "variante" and quote is not None:
        out.append("\x02« " + _flat("".join(quote.itertext())) + " » " + author[quote])
    for child in e:
        if child.tag in ("indent", "variante"):
            _senses(child, "", author, out)


def _entry(e):
    author, last = {}, ""
    for c in e.iter("cit"):                       # "ID." means whoever was quoted just before
        name = c.get("aut", "")
        last = last if name in ("ID.", "") else name
        author[c] = last if name == "ID." else name
    head = [_flat("".join(x.itertext())) for tag in ("nature", "prononciation") for x in e.findall("entete/" + tag)]
    out = ["\x01" + " · ".join(head)] if head else []
    senses = e.findall("corps/variante")
    for i, v in enumerate(senses):
        _senses(v, f"{v.get('num') or i + 1}. " if len(senses) > 1 else "", author, out)
    if not senses:
        for x in e.findall("entete/indent"):
            _senses(x, "", author, out)
    return "".join(line.rstrip() + "\n" for line in out)


def _headwords(term):
    """"ABSENT, ENTE" is absent; "ABSENTER (S')" absenter; "ABLE ou ABLETTE" both."""
    term = re.sub(r"\(.*?\)", "", term).split(",")[0]
    return [w.strip().lower().replace("’", "'") for w in re.split(r"\bOU\b", term) if w.strip()]


def _plain(word):
    word = word.replace("œ", "oe").replace("æ", "ae")
    return "".join(c for c in unicodedata.normalize("NFD", word) if not unicodedata.combining(c))


def build_littre(xml_files, lexique):
    """The files the reader wants, from the XML of each letter and Lexique383.txt."""
    entries = {}
    for data in xml_files:
        for e in ET.fromstring(data).iter("entree"):
            text = _entry(e)
            for head in _headwords(e.get("terme", "")):
                entries[head] = entries.get(head, "") + text
    body, index, at = [], [], 0
    for head in sorted(entries, key=str.encode):
        data = entries[head].encode()
        body.append(data)
        index.append(f"{head}\t{at}\t{len(data)}\n")
        at += len(data)
    # Littré spells some words the old way (collége, poëme): a modern one finds its only namesake
    by_plain = {}
    for head in entries:
        by_plain.setdefault(_plain(head), []).append(head)
    rows = lexique.decode("latin-1").split("\n")
    columns = rows[0].split("\t")
    ortho, lemma = columns.index("1_ortho"), columns.index("3_lemme")
    counts = [i for i, c in enumerate(columns) if c.endswith(("_freqfilms2", "_freqlivres"))]
    forms = {}
    for row in rows[1:]:
        cells = row.rstrip("\r").split("\t")
        if len(cells) < len(columns):
            continue
        word, head = cells[ortho].lower().replace("’", "'"), cells[lemma].lower().replace("’", "'")
        if head not in entries:
            near = by_plain.get(_plain(head), [])
            if len(near) != 1:
                continue
            head = near[0]
        often = sum(float(cells[i].replace(",", ".") or 0) for i in counts)
        spellings = {word, word.replace("oe", "œ")} if "œ" in head else {word}
        for spelt in spellings:
            heads = forms.setdefault(spelt, {})
            heads[head] = heads.get(head, 0) + often
    lines = [word + "\t" + "\t".join(sorted(heads, key=lambda h: (-heads[h], h))) + "\n"
             for word, heads in sorted(forms.items(), key=lambda f: f[0].encode()) if list(heads) != [word]]
    return {"littre.dict": b"".join(body), "littre.index": "".join(index).encode(), "littre.forms": "".join(lines).encode()}
