#!/usr/bin/env python3
"""Writes a few small EPUB files for the tests and the simulator."""
import sys, zipfile, os, struct, zlib

T1 = ("Aside from those more obvious considerations touching Moby Dick, which could not but occasionally awaken in any man\u2019s soul some alarm, there was another thought, or rather vague, nameless horror concerning him, which at times by its intensity completely overpowered all the rest; and yet so mystical and well nigh ineffable was it, that I almost despair of putting it in a comprehensible form.")
T2 = ("It was the whiteness of the whale that above all things appalled me. But how can I hope to explain myself here; and yet, in some dim, random way, explain myself I must, else all these chapters might be naught.")
T3 = ("Though in many natural objects, whiteness refiningly enhances beauty, as if imparting some special virtue of its own, as in marbles, japonicas, and pearls; and though various nations have in some way recognised a certain royal preeminence in this hue; even the barbaric, grand old kings of Pegu placing the title \u201cLord of the White Elephants\u201d above all their other magniloquent ascriptions of dominion.")
T4 = ("And of all these things the Albino whale was the symbol. Wonder ye then at the <i>fiery hunt</i>?")

def book(path, title, author, chapters, nav=True, one_file=False, lang=""):
    z = zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED)
    z.writestr("mimetype", "application/epub+zip", zipfile.ZIP_STORED)
    z.writestr("META-INF/container.xml", '<?xml version="1.0"?><container version="1.0"><rootfiles><rootfile full-path="OEBPS/content.opf"/></rootfiles></container>')
    files, points = [], []
    if one_file:
        body = "".join(f'<h2 id="c{i}">{t}</h2>' + "".join(f"<p>{p}</p>" for p in ps) for i, (t, ps) in enumerate(chapters))
        files.append(("all.xhtml", body))
        points = [(t, f"all.xhtml#c{i}") for i, (t, ps) in enumerate(chapters)]
    else:
        for i, (t, ps) in enumerate(chapters):
            files.append((f"c{i}.xhtml", f"<h2>{t}</h2>" + "".join(f"<p>{p}</p>" for p in ps)))
            points.append((t, f"c{i}.xhtml"))
    items = "".join(f'<item id="f{i}" href="{n}" media-type="application/xhtml+xml"/>' for i, (n, _) in enumerate(files))
    refs = "".join(f'<itemref idref="f{i}"/>' for i in range(len(files)))
    if nav:
        items += '<item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>'
        z.writestr("OEBPS/toc.ncx", '<?xml version="1.0"?><ncx><navMap>' + "".join(f'<navPoint><navLabel><text>{t}</text></navLabel><content src="{h}"/></navPoint>' for t, h in points) + "</navMap></ncx>")
    z.writestr("OEBPS/content.opf", f'<?xml version="1.0"?><package xmlns:dc="http://purl.org/dc/elements/1.1/"><metadata><dc:title>{title}</dc:title><dc:creator>{author}</dc:creator>{"<dc:language>" + lang + "</dc:language>" if lang else ""}</metadata><manifest>{items}</manifest><spine toc="ncx">{refs}</spine></package>')
    for n, body in files:
        z.writestr("OEBPS/" + n, f'<?xml version="1.0"?><html xmlns="http://www.w3.org/1999/xhtml"><head><title>x</title></head><body>{body}</body></html>')
    z.close()

def structure(path):
    """Front matter, then a chapter with an epigraph and subheadings, as publishers mark them."""
    z = zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED)
    z.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="content.opf"/></rootfiles></container>')
    z.writestr("content.opf", '<package><metadata><dc:title>Laws</dc:title><dc:creator>A</dc:creator></metadata><manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/><item id="b" href="b.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="a"/><itemref idref="b"/></spine><guide><reference type="text" href="b.xhtml"/></guide></package>')
    z.writestr("a.xhtml", "<html><body><p>Also by the author</p></body></html>")
    z.writestr("b.xhtml", f'<html><body><h1>Introduction</h1><p class="x03-Chapter-Epigraph">{T2}</p><p class="x04-Body-Text">{T1}</p><h3>Confirmation <i>Bias</i></h3><p class="x05-Head-A-Key">Keys to Human Nature</p><p>{T3}</p></body></html>')
    z.close()

def parts(path, nav):
    """A contents list with chapters nested under a part that has no text of its own."""
    page = lambda title, body: f'<html><body><h1>{title}</h1>{body}</body></html>'
    z = zipfile.ZipFile(path, "w")
    z.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="c.opf"/></rootfiles></container>')
    for name, title, body in [("a", "Preface", f"<p>{T1}</p>"), ("b", "Book One: A Family", ""),
                              ("c", "1. Fyodor", f"<p>{T2}</p>"), ("d", "2. Elders", f"<p>{T3}</p>")]:
        z.writestr(f"{name}.xhtml", page(title, body))
    if nav:
        toc, kind = "nav.xhtml", 'properties="nav" media-type="application/xhtml+xml"'
        z.writestr(toc, '<html><body><nav epub:type="toc"><ol><li><a href="a.xhtml">Preface</a></li>'
                        '<li><span>Book One: A Family</span><ol><li><a href="c.xhtml">1. Fyodor</a></li>'
                        '<li><a href="d.xhtml">2. Elders</a></li></ol></li></ol></nav></body></html>')
    else:
        toc, kind = "t.ncx", 'media-type="application/x-dtbncx+xml"'
        point = lambda f, t, inside="": f'<navPoint><navLabel><text>{t}</text></navLabel><content src="{f}.xhtml"/>{inside}</navPoint>'
        z.writestr(toc, "<ncx><navMap>" + point("a", "Preface")
                   + point("b", "Book One: A Family", point("c", "1. Fyodor") + point("d", "2. Elders")) + "</navMap></ncx>")
    items = "".join(f'<item id="{n}" href="{n}.xhtml" media-type="application/xhtml+xml"/>' for n in "abcd")
    refs = "".join(f'<itemref idref="{n}"/>' for n in "abcd")
    z.writestr("c.opf", f'<package xmlns:dc="x"><metadata><dc:title>Parts</dc:title></metadata><manifest>{items}'
                        f'<item id="t" href="{toc}" {kind}/></manifest><spine>{refs}</spine></package>')
    z.close()

def noted(path):
    """Footnotes as publishers make them, and a picture."""
    def png(w, h):
        row = b"".join(b"\x00" + bytes(40 if (x // 40 + y // 40) % 2 else 220 for x in range(w)) for y in range(h))
        chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
        return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(row)) + chunk(b"IEND", b"")
    long = " ".join([T3] * 5)
    body = (f'<h1>Of Notes</h1><p class="n">CHAPTER</p><p class="t"><b>Of Notes</b></p><p>{T1} The whale<a epub:type="noteref" href="#a">1</a> is white.</p>'
            f'<p>{T2} So is the bear.<sup><a id="r2" href="#b">2</a></sup> And the shark<a href="notes.xhtml#c">[3]</a> too.</p>'
            f'<figure><img src="art/whale.png"/><figcaption>The <i>Sperm</i> Whale</figcaption></figure>'
            f'<img src="art/tiny.png"/><p>{T3} See page <a href="#far">12</a> for more.</p>'
            + "".join(f"<p>{p}</p>" for p in [T1, T2, T3] * 3)
            + '<aside epub:type="footnote" id="a"><p>A short note, <i>briefly</i>.</p></aside>'
            f'<p class="footnote" id="b"><a href="#r2">2.</a> {long}</p>'
            f'<p id="far">{T2}</p>')
    notes = f'<h1>Notes</h1><div><p><a id="c">3.</a> {T4}</p></div>'
    z = zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED)
    z.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="c.opf"/></rootfiles></container>')
    z.writestr("c.opf", '<package><metadata><dc:title>Notes</dc:title><dc:creator>A</dc:creator></metadata><manifest>'
               '<item id="a" href="a.xhtml" media-type="application/xhtml+xml"/><item id="n" href="notes.xhtml" media-type="application/xhtml+xml"/>'
               '</manifest><spine><itemref idref="a"/><itemref idref="n"/></spine></package>')
    for name, text in (("a", body), ("notes", notes)):
        z.writestr(f"{name}.xhtml", f'<html xmlns="http://www.w3.org/1999/xhtml"><head><title>x</title></head><body>{text}</body></html>')
    z.writestr("art/whale.png", png(400, 280))
    z.writestr("art/tiny.png", png(30, 30))
    z.close()

def main(out):
    os.makedirs(out, exist_ok=True)
    structure(f"{out}/../structure.epub")
    noted(f"{out}/../noted.epub")
    book(f"{out}/../parts.epub", "Parts", "A", [("1. First", [T1]), ("2. Second", [T1]), ("Chapter 1", [T1])])
    book(f"{out}/../giant.epub", "Giant", "A", [("1. All of it", [T1] * 2000)])
    parts(f"{out}/../parts-ncx.epub", nav=False)
    parts(f"{out}/../parts-nav.epub", nav=True)
    book(f"{out}/../candide.epub", "Candide", "Voltaire", [("Un", ["Il y avait en Westphalie."])], lang="fr-FR")
    body = [T1, T2, T3] * 4 + [T4]
    chapters = [(f"CHAPTER {n}. {name}", body) for n, name in
                [(41, "Moby Dick"), (42, "The Whiteness of the Whale"), (43, "Hark!"), (44, "The Chart")]]
    book(f"{out}/moby.epub", "Moby-Dick", "Herman Melville", chapters)
    book(f"{out}/emma.epub", "Emma", "Jane Austen", [("Chapter I", [T2, T3] * 6)], one_file=True)
    book(f"{out}/persuasion.epub", "Persuasion", "Jane Austen", [("One", [T3, T1] * 4), ("Two", [T2] * 8)], one_file=True)
    book(f"{out}/frankenstein.epub", "Frankenstein", "Mary Shelley", [("Letter 1", [T1] * 5)], nav=False)

main(sys.argv[1])
