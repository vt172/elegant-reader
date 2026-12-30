import subprocess
import hashlib, io, json, os, shutil, sys, tempfile, threading, unittest, urllib.request, urllib.error, zipfile

TMP = tempfile.mkdtemp()
os.environ["ER_HOME"] = os.path.join(TMP, "home")
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import er_app
import er_mtp
import er_meta


def epub(title, author, extra=None):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        z.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="c.opf"/></rootfiles></container>')
        z.writestr("c.opf", f'<package xmlns:dc="http://purl.org/dc/elements/1.1/"><metadata><dc:title>{title}</dc:title>'
                            f'<dc:creator>{author}</dc:creator></metadata></package>')
    return out.getvalue()


class Folder(unittest.TestCase):
    make = staticmethod(er_mtp.FolderDevice)

    def setUp(self):
        self.k = tempfile.mkdtemp(dir=TMP)
        shutil.rmtree(er_app.HOME, ignore_errors=True)
        os.makedirs(f"{self.k}/documents/x.sdr")
        os.makedirs(f"{self.k}/extensions/elegant-reader")
        os.makedirs(f"{self.k}/elegant-reader")
        self.put("documents/old.epub", epub("Emma", "Jane Austen"))
        self.put("extensions/elegant-reader/elegant-reader", b"v1")
        self.put("elegant-reader/state.tsv", b"keep me")
        self.app = er_app.Companion(self.device())

    def device(self):
        return self.make(self.k)

    def put(self, path, data):
        with open(os.path.join(self.k, path), "wb") as f:
            f.write(data)

    def get(self, path):
        with open(os.path.join(self.k, path), "rb") as f:
            return f.read()

    def test_send_books_sections_authors(self):
        s = self.app.state()
        self.assertEqual([b["title"] for b in s["books"]], ["Emma"])
        self.assertTrue(s["reader"])
        staged = self.app.stage("Moby: Dick?.EPUB", epub("Moby-Dick", "Herman Melville"))
        s = self.app.send({"add": [staged["token"]], "remove": ["documents/old.epub", "elegant-reader/state.tsv"],
                           "sections": [{"name": "Sea | air", "line": "Salt.\nAnd more.", "titles": ["Moby-Dick"]}],
                           "authors": [["Herman Melville", "He went to sea."], ["Nobody", ""]], "size": 24})
        self.assertEqual([b["title"] for b in s["books"]], ["Moby-Dick"])
        self.assertEqual(self.get("elegant-reader/sections.txt"), b"# Sea / air | Salt. And more.\nMoby-Dick\n")
        self.assertEqual(self.get("elegant-reader/authors.txt"), b"Herman Melville | He went to sea.\n")
        self.assertEqual(self.get("elegant-reader/size.txt"), b"24\n")
        self.assertEqual(self.get("elegant-reader/state.tsv"), b"keep me")      # never touched
        self.assertEqual(s["sections"][0]["titles"], ["Moby-Dick"])
        self.assertEqual(s["size"], 24)

    def zip_of(self, files):
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w") as z:
            for n, d in files.items():
                z.writestr(n, d)
        return out.getvalue()

    def test_the_app_updates_itself_all_or_nothing(self):
        home = tempfile.mkdtemp(dir=TMP)
        for n in er_app.APP_FILES:
            if n not in er_app.FONTS + ("VERSION",):  # those join the folder when the app is built
                shutil.copy(os.path.join(er_app.HERE, n), home)
        self.app.home_of_app = home
        def release(page, digest=None):
            served = {"app/index.html": page}
            manifest = {"version": "9", "files": {}, "app": {"index.html": digest or hashlib.sha256(page).hexdigest()}}
            self.app._fetch = lambda p, *_: json.dumps(manifest).encode() if p == "manifest.json" else served[p]
            return manifest
        before = open(os.path.join(home, "index.html"), "rb").read()
        self.assertFalse(self.app.app_is_behind(release(before)))
        release(b"new page", digest="0" * 64)
        with self.assertRaises(er_mtp.DeviceError):
            self.app.update_app()
        self.assertEqual(open(os.path.join(home, "index.html"), "rb").read(), before)
        self.assertTrue(self.app.app_is_behind(release(b"new page")))
        self.app.update_app()
        self.assertEqual(open(os.path.join(home, "index.html"), "rb").read(), b"new page")
        self.assertTrue(self.app.restart)

    def test_update_and_rollback(self):
        self.app.update_zip(self.zip_of({"extensions/elegant-reader/elegant-reader": b"v2",
                                         "extensions/elegant-reader/VERSION": b"0.2\n",
                                         "extensions/elegant-reader/assets/fonts/A.ttf": b"f"}))
        self.assertEqual(self.get("extensions/elegant-reader/elegant-reader"), b"v2")
        self.assertEqual(self.app.state()["installed"], "0.2")
        self.app.rollback()
        self.assertEqual(self.get("extensions/elegant-reader/elegant-reader"), b"v1")

    def test_a_half_done_update_still_looks_old(self):
        self.app.update_zip(self.zip_of({"extensions/elegant-reader/elegant-reader": b"v1",
                                         "extensions/elegant-reader/VERSION": b"0.1\n"}))
        write = self.app.device.write

        def cut(local, path):
            if path.endswith("/elegant-reader"):
                raise er_mtp.DeviceError("The cable came out.")
            write(local, path)
        self.app.device.write = cut
        with self.assertRaises(er_mtp.DeviceError):
            self.app.update_zip(self.zip_of({"extensions/elegant-reader/VERSION": b"0.2\n",
                                             "extensions/elegant-reader/elegant-reader": b"v2"}))
        self.app.device.write = write
        self.assertEqual(self.app.state()["installed"], "0.1")

    def test_update_cannot_write_elsewhere(self):
        for bad in ("documents/old.epub", "extensions/elegant-reader/../../x", "system/x"):
            with self.assertRaises(er_mtp.DeviceError):
                self.app.update_zip(self.zip_of({"extensions/elegant-reader/elegant-reader": b"v2", bad: b"!"}))
        self.assertEqual(self.get("extensions/elegant-reader/elegant-reader"), b"v1")

    def test_update_from_release(self):
        files = {"extensions/elegant-reader/elegant-reader": b"v3"}
        manifest = {"version": "0.3", "files": {p: hashlib.sha256(d).hexdigest() for p, d in files.items()}}
        self.app._fetch = lambda p, *_: json.dumps(manifest).encode() if p == "manifest.json" else files[p]
        self.assertEqual(self.app.update()["changed"], 1)
        files["extensions/elegant-reader/elegant-reader"] = b"damaged"
        with self.assertRaises(er_mtp.DeviceError):
            self.app.update()
        self.assertEqual(self.get("extensions/elegant-reader/elegant-reader"), b"v3")

    def test_server_needs_key(self):
        server = er_app.make_server(self.app, "k")
        threading.Thread(target=server.serve_forever, daemon=True).start()
        url = f"http://127.0.0.1:{server.server_address[1]}/api/state"
        with self.assertRaises(urllib.error.HTTPError):
            urllib.request.urlopen(url)
        r = urllib.request.urlopen(urllib.request.Request(url, headers={"X-Key": "k"}))
        self.assertEqual(len(json.load(r)["books"]), 1)
        server.shutdown()


LITTRE_XML = """<?xml version="1.0" encoding="utf-8"?><xmlittre lettre="A">
<entree terme="AIMER" sens="1"><entete><prononciation>è-mé</prononciation><nature>v. a.</nature>
<indent>J'aime, tu aimes.</indent></entete>
<résumé><variante num="1" option="résumé">En bref.</variante></résumé>
<corps><variante num="1">Avoir de l'affection. <cit aut="RAC." ref="Phèd.">Elle a aimé ; hélas !</cit>
<cit aut="CORN.">Seconde.</cit><indent><nature>Absolument</nature>. Il aime. <cit aut="ID.">Encore une.</cit></indent></variante>
<variante num="2">Trouver <i>bon</i>. <cit aut="ID.">J'aime le vin.</cit></variante></corps>
<rubrique nom="ÉTYMOLOGIE"><indent>Latin amare.</indent></rubrique></entree>
<entree terme="ABSENT, ENTE"><entete><nature>adj.</nature></entete><corps><variante>Éloigné.</variante></corps></entree>
<entree terme="ABSENTER (S')"><entete><nature>v. réfl.</nature></entete><corps><variante num="1">S'éloigner.</variante></corps></entree>
<entree terme="COLLÉGE"><entete><nature>s. m.</nature></entete><corps><variante num="1">Corps.</variante></corps></entree>
<entree terme="PORTE" sens="1"><entete><nature>s. f.</nature></entete><corps><variante num="1">Ouverture.</variante></corps></entree>
<entree terme="PORTE" sens="2"><entete><nature>adj.</nature></entete><corps><variante num="1">Veine porte.</variante></corps></entree>
<entree terme="SŒUR"><entete><nature>s. f.</nature></entete><corps><variante num="1">Fille.</variante></corps></entree>
<entree terme="PORTER"><entete><nature>v. a.</nature></entete><corps><variante num="1">Soutenir.</variante></corps></entree>
</xmlittre>""".encode()


def lexique():
    rows = [("aimaient", "aimer", "1"), ("aimer", "aimer", "9"), ("absentes", "absent", "2"), ("collèges", "collège", "3"),
            ("collège", "collège", "9"), ("portes", "porte", "90"), ("portes", "porter", "5"), ("porte", "porter", "80"),
            ("porte", "porte", "40"), ("zzz", "zzzer", "1"),
            ("soeur", "soeur", "8"), ("soeurs", "soeur", "4")]
    head = ["1_ortho", "3_lemme", "9_freqfilms2", "10_freqlivres"]
    return ("\t".join(head) + "\n" + "".join(f"{o}\t{l}\t{f}\t{f}\n" for o, l, f in rows)).encode("latin-1")


class Littre(unittest.TestCase):
    def setUp(self):
        self.files = er_meta.build_littre([LITTRE_XML], lexique())
        self.index = dict(line.split("\t", 1) for line in self.files["littre.index"].decode().splitlines())

    def entry(self, head):
        at, n = map(int, self.index[head].split("\t"))
        return self.files["littre.dict"][at:at + n].decode()

    def test_an_entry_keeps_senses_and_one_quotation_each(self):
        text = self.entry("aimer")
        self.assertEqual(text.split("\n")[0], "\x01v. a. · è-mé")
        self.assertIn("1. Avoir de l'affection.\n\x02« Elle a aimé\u00a0; hélas\u00a0! » RAC.\n", text)
        self.assertIn("Absolument. Il aime.\n", text)
        self.assertIn("2. Trouver bon.\n\x02« J'aime le vin. » CORN.\n", text)      # "ID." is named
        self.assertNotIn("ID.", text)
        for gone in ("Seconde", "Encore une", "Latin", "En bref", "tu aimes"):
            self.assertNotIn(gone, text)

    def test_headwords_and_forms(self):
        lines = self.files["littre.index"].split(b"\n")[:-1]
        keys = [x.split(b"\t")[0] for x in lines]
        self.assertEqual(keys, sorted(keys))                     # the reader searches by halves
        self.assertEqual(sorted(self.index), ["absent", "absenter", "aimer", "collége", "porte", "porter", "sœur"])
        self.assertIn("Veine porte.", self.entry("porte"))       # homographs share a key
        forms = dict(x.split("\t", 1) for x in self.files["littre.forms"].decode().splitlines())
        self.assertEqual(forms["aimaient"], "aimer")
        self.assertEqual(forms["portes"], "porte\tporter")       # commonest first
        self.assertEqual(forms["porte"], "porter\tporte")
        self.assertEqual(forms["collèges"], "collége")           # Littré's spelling
        self.assertEqual(forms["collège"], "collége")
        self.assertNotIn("aimer", forms)
        for spelt in ("soeur", "soeurs", "sœurs"):               # books write it either way
            self.assertEqual(forms[spelt], "sœur")
        self.assertNotIn("sœur", forms)
        self.assertNotIn("zzz", forms)

    def test_add_and_remove(self):
        k = tempfile.mkdtemp(dir=TMP)
        shutil.rmtree(er_app.HOME, ignore_errors=True)
        os.makedirs(f"{k}/documents")
        os.makedirs(f"{k}/extensions/elegant-reader")
        app = er_app.Companion(er_mtp.FolderDevice(k))
        app._littre_sources = lambda: ([LITTRE_XML], lexique())
        self.assertFalse(app.state()["littre"])
        app.add_littre()
        self.assertTrue(app.state()["littre"])
        for name, data in self.files.items():
            with open(f"{k}/extensions/elegant-reader/assets/{name}", "rb") as f:
                self.assertEqual(f.read(), data)
        app.remove_littre()
        self.assertFalse(app.state()["littre"])
        self.assertEqual(os.listdir(f"{k}/extensions/elegant-reader/assets"), [])

    def test_a_source_that_is_not_what_was_expected_is_refused(self):
        app = er_app.Companion(er_mtp.FolderDevice(TMP))
        app._get = lambda url: b"something else"
        with self.assertRaises(er_app.DeviceError):
            app._littre_sources()


class Meta(unittest.TestCase):
    def test_question_is_cleaned(self):
        self.assertEqual(er_meta.tidy("The Deepest Acceptance - Radical Awakening -- Foster, Jeff -- 2012 -- x", "Unknown"),
                         ("The Deepest Acceptance", "Jeff Foster"))
        self.assertEqual(er_meta.tidy("Emma (Penguin Classics): A Novel", "Austen, Jane"), ("Emma", "Jane Austen"))

    def test_best_match(self):
        docs = [{"title": "Emma's war", "author_name": ["Deborah Scroggins"], "edition_count": 9},
                {"title": "Emma", "author_name": ["Jane Austen"], "edition_count": 900},
                {"title": "Emma", "author_name": ["Someone Else"], "edition_count": 2000}]
        asked = []
        def get(params):
            asked.append(params)
            return {"docs": docs}
        self.assertEqual(er_meta.lookup("EMMA", "austen, jane", get),
                         {"title": "Emma", "author": "Jane Austen", "sure": True})
        self.assertEqual(set(asked[0]), {"title", "author", "fields", "limit"})     # nothing else leaves
        self.assertIsNone(er_meta.lookup("Zebra crossings", "Jane Austen", get))
        self.assertFalse(er_meta.lookup("Emma", "Unknown", get)["sure"])
        self.assertEqual(er_meta.title_case("The laws of human nature"), "The Laws of Human Nature")

    def test_only_the_two_fields_change(self):
        opf = (b'<?xml version="1.0"?><package xmlns="http://www.idpf.org/2007/opf" xmlns:o="http://www.idpf.org/2007/opf">'
               b'<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title id="t">old</dc:title>'
               b'<dc:creator o:file-as="X, Y" o:role="aut">Y X</dc:creator><dc:language>en</dc:language></metadata>'
               b'<manifest/></package>')
        out = er_meta.rewrite_opf(opf, "War & Peace", "Leo Tolstoy")
        self.assertIn(b'<dc:title id="t">War &amp; Peace</dc:title>', out)
        self.assertIn(b'<dc:creator o:role="aut">Leo Tolstoy</dc:creator><dc:language>en</dc:language>', out)


class Retitle(unittest.TestCase):
    setUp, device, put, get = Folder.setUp, Folder.device, Folder.put, Folder.get
    make = staticmethod(er_mtp.FolderDevice)

    def test_book_sections_and_lines_move_together(self):
        self.put("documents/old.epub", epub("emma -- x", "austen, jane"))
        self.put("extensions/elegant-reader/VERSION", b"0.8\n")
        self.put("elegant-reader/sections.txt", b"# Hearts | Sense.\nemma -- x\n")
        self.put("elegant-reader/authors.txt", b"austen, jane | Sharp.\n")
        before = self.get("documents/old.epub")
        out = self.app.retitle([{"path": "documents/old.epub", "title": "Emma", "author": "Jane Austen"}])
        self.assertEqual((out["changed"], out["failed"]), (1, []))
        self.assertEqual([(b["title"], b["author"]) for b in out["books"]], [("Emma", "Jane Austen")])
        self.assertEqual(self.get("elegant-reader/sections.txt"), b"# Hearts | Sense.\nEmma\n")
        self.assertEqual(self.get("elegant-reader/authors.txt"), b"Jane Austen | Sharp.\n")
        self.assertEqual(self.get("elegant-reader/retitled.txt"), b"old.epub\n")
        self.assertEqual(self.get("elegant-reader/state.tsv"), b"keep me")
        kept = os.listdir(f"{er_app.HOME}/originals")
        with open(f"{er_app.HOME}/originals/{kept[0]}", "rb") as f:
            self.assertEqual(f.read(), before)

    def test_old_reader_is_updated_first(self):
        self.put("extensions/elegant-reader/VERSION", b"0.7\n")
        with self.assertRaises(er_mtp.DeviceError):
            self.app.retitle([{"path": "documents/old.epub", "title": "Emma", "author": "J. Austen"}])


class Sync(unittest.TestCase):
    setUp, device, put, get = Folder.setUp, Folder.device, Folder.put, Folder.get
    make = staticmethod(er_mtp.FolderDevice)

    def source(self, name, title):
        with open(os.path.join(self.shelf, name), "wb") as f:
            f.write(epub(title, "A"))

    def test_sending_unasked_keeps_removals_waiting(self):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        self.source("new.epub", "New")
        self.app.set_folder(self.shelf)
        self.app.send({"add": [b["token"] for b in self.app.sync()["add"]], "auto": True})
        self.source("other.epub", "Other")
        os.remove(os.path.join(self.shelf, "new.epub"))
        plan = self.app.sync()
        self.app.send({"add": [b["token"] for b in plan["add"]], "remove": [], "auto": True})
        self.assertEqual(self.app.sync()["remove"], ["documents/new.epub"])     # still asked about
        self.assertTrue(os.path.exists(f"{self.k}/documents/new.epub"))

    def test_the_folder_gets_what_the_kindle_has(self):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        self.app.set_folder(self.shelf)                              # empty, and nothing tracked yet
        self.assertEqual(self.app.sync()["copied"], 1)               # old.epub comes home
        self.assertTrue(os.path.exists(f"{self.shelf}/old.epub"))
        added = self.app.stage("hand.epub", epub("Hand", "A"))
        self.app.send({"add": [added["token"]]})
        self.assertTrue(os.path.exists(f"{self.shelf}/hand.epub"))
        plan = self.app.sync()
        self.assertEqual((plan["add"], plan["remove"], plan["copied"]), ([], [], 0))
        os.remove(f"{self.shelf}/hand.epub")                          # taken out: asked about, not copied back
        plan = self.app.sync()
        self.assertEqual((plan["remove"], plan["copied"]), (["documents/hand.epub"], 0))

    def synced(self, *books):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        for name, title in books:
            self.source(name, title)
        self.app.set_folder(self.shelf)
        self.app.send({"add": [b["token"] for b in self.app.sync()["add"]]})

    def test_removed_in_the_app_leaves_the_folder_too(self):
        self.synced(("gone.epub", "Gone"), ("edited.epub", "Edited"))
        self.source("edited.epub", "Edited since")
        self.app.send({"remove": ["documents/gone.epub", "documents/edited.epub"], "folder": True})
        self.assertFalse(os.path.exists(f"{self.shelf}/gone.epub"))
        self.assertTrue(os.path.exists(f"{self.shelf}/edited.epub"))          # changed since: the folder wins
        self.assertNotIn("gone.epub", [b["file"] for b in self.app.sync()["add"]])

    def test_gone_from_the_kindle_is_asked_about(self):
        self.synced(("a.epub", "A"), ("b.epub", "B"))
        for name in ("a.epub", "b.epub"):
            os.remove(f"{self.k}/documents/{name}")
        plan = self.app.sync()
        self.assertEqual((plan["add"], plan["lost"]), ([], ["a.epub", "b.epub"]))
        self.app.lost_books(["a.epub"], "send")
        self.app.lost_books(["b.epub"], "delete")
        self.assertFalse(os.path.exists(f"{self.shelf}/b.epub"))
        self.assertEqual([x["file"] for x in self.app.sync()["add"]], ["a.epub"])

    def test_a_renamed_file_is_the_same_book(self):
        self.synced(("first.epub", "Same"))
        os.rename(f"{self.shelf}/first.epub", f"{self.shelf}/second.epub")
        for _ in range(2):
            plan = self.app.sync()
            self.assertEqual((plan["add"], plan["remove"], plan["copied"]), ([], [], 0))
        self.assertTrue(os.path.exists(f"{self.k}/documents/first.epub"))
        self.app.send({"remove": ["documents/first.epub"], "folder": True})
        self.assertFalse(os.path.exists(f"{self.shelf}/second.epub"))

    def test_a_different_book_of_the_same_name_is_left_alone(self):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        self.source("old.epub", "Something else entirely")
        self.app.set_folder(self.shelf)
        self.app.state()
        plan = self.app.sync()
        self.assertEqual(plan["add"], [])
        self.assertIn("different book", plan["skipped"][0])

    def test_a_new_title_is_written_into_both(self):
        self.synced(("t.epub", "Old title"))
        self.app._retitle_copy("documents/t.epub", "New title", "A")
        self.assertEqual(er_app.book_meta(f"{self.shelf}/t.epub", "t.epub")[0], "New title")
        self.assertEqual(self.app.sync()["add"], [])

    def test_folder_stays_in_step(self):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        self.source("new.epub", "New")
        self.source("notes.txt", "ignored")
        self.app.set_folder(self.shelf)

        plan = self.app.sync()                      # old.epub was never in the folder: left alone
        self.assertEqual(([b["file"] for b in plan["add"]], plan["remove"]), (["new.epub"], []))
        self.assertFalse(os.path.exists(f"{self.k}/documents/new.epub"))     # nothing moves until Send
        self.app.send({"add": [b["token"] for b in plan["add"]], "remove": []})
        self.assertEqual(self.app.sync()["add"], [])

        self.put("documents/new.epub", epub("Cleaned", "A"))       # titles rewritten on the Kindle
        self.assertEqual(self.app.sync()["add"], [])
        self.source("new.epub", "Second edition")                  # the folder's copy changed
        self.assertEqual(len(self.app.sync()["add"]), 1)

        self.source("other.epub", "Other")
        os.remove(os.path.join(self.shelf, "new.epub"))
        plan = self.app.sync()
        self.assertEqual(plan["remove"], ["documents/new.epub"])
        self.assertTrue(os.path.exists(f"{self.k}/documents/new.epub"))     # only proposed
        self.app.keep(plan["remove"])
        self.assertEqual(self.app.sync()["remove"], [])

    def test_a_big_folder_does_not_list_the_kindle_once_per_book(self):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        for i in range(60):
            self.source(f"b{i}.epub", f"Book {i}")
        self.app.set_folder(self.shelf)
        listings, real = [], self.app.device._children
        self.app.device._children = lambda parent: listings.append(parent) or real(parent)
        plan = self.app.sync()
        self.app.send({"add": [b["token"] for b in plan["add"]], "remove": []})
        self.assertLess(len(listings), 12)
        opened, self.app._stage_file = [], lambda *a: opened.append(a)
        self.assertEqual((self.app.sync()["add"], opened), ([], []))

    def test_books_synced_by_the_previous_version_are_not_sent_again(self):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        self.source("old.epub", "Old")
        self.app._save("sync.json", {"folder": self.shelf, "files": {"old.epub": "a-whole-file-hash"}})
        self.assertEqual(self.app.sync()["add"], [])
        os.remove(os.path.join(self.shelf, "old.epub"))
        self.source("kept.epub", "Kept")
        self.assertEqual(self.app.sync()["remove"], ["documents/old.epub"])

    def test_a_removed_book_is_not_put_back_by_the_folder(self):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        self.source("twin.epub", "Twin")
        self.app.set_folder(self.shelf)
        self.app.send({"add": [b["token"] for b in self.app.sync()["add"]], "remove": []})
        self.app.send({"add": [], "remove": ["documents/twin.epub"]})
        self.assertEqual(self.app.sync()["add"], [])
        self.source("twin.epub", "Twin, revised")
        self.assertEqual(len(self.app.sync()["add"]), 1)

    def test_an_empty_or_missing_folder_removes_nothing(self):
        self.shelf = tempfile.mkdtemp(dir=TMP)
        self.app.set_folder(self.shelf)
        self.assertEqual(self.app.sync()["copied"], 1)          # empty from the start: it is filled
        os.remove(f"{self.shelf}/old.epub")                     # emptied all at once: nothing happens
        with self.assertRaises(er_mtp.DeviceError):
            self.app.sync()
        os.rmdir(self.shelf)
        with self.assertRaises(er_mtp.DeviceError):
            self.app.sync()


class Protected(unittest.TestCase):
    setUp, device, put = Folder.setUp, Folder.device, Folder.put
    make = staticmethod(er_mtp.FolderDevice)

    @staticmethod
    def locked(*algorithms):
        data = io.BytesIO(epub("T", "A"))
        with zipfile.ZipFile(data, "a") as z:
            z.writestr("META-INF/encryption.xml", "<e>" + "".join(
                f'<d><EncryptionMethod Algorithm="{a}"/></d>' for a in algorithms) + "</e>")
        return data.getvalue()

    def test_only_books_that_cannot_open_are_listed(self):
        aes = "http://www.w3.org/2001/04/xmlenc#aes128-cbc"
        self.put("documents/drm.epub", self.locked(aes))
        self.put("documents/mixed.epub", self.locked("http://www.idpf.org/2008/embedding", aes))
        self.put("documents/fonts.epub", self.locked("http://ns.adobe.com/pdf/enc#RC"))
        self.put("documents/broken.epub", b"not a zip")
        self.assertEqual(sorted(self.app.protected()["paths"]), ["documents/drm.epub", "documents/mixed.epub"])
        self.app.device.read = lambda *a: self.fail("read again")
        self.assertEqual(len(self.app.protected()["paths"]), 2)


class Focus(unittest.TestCase):
    setUp, device, put = Folder.setUp, Folder.device, Folder.put
    make = staticmethod(er_mtp.FolderDevice)

    def test_four_at_most_and_they_follow_a_new_title(self):
        self.put("documents/a.epub", epub("Old", "A"))
        state = self.app.send({"focus": ["Old", "B", "C", "D", "E"]})
        self.assertEqual(state["focus"], ["Old", "B", "C", "D"])
        self.app._carry("documents/a.epub", {"Old": "New"}, {})
        self.assertEqual(self.app.state()["focus"], ["New", "B", "C", "D"])
        self.assertEqual(self.app.send({"focus": []})["focus"], [])


class Reading(unittest.TestCase):
    setUp, device, put = Folder.setUp, Folder.device, Folder.put
    make = staticmethod(er_mtp.FolderDevice)

    def test_the_place_in_each_book_comes_from_the_reader(self):
        def row(name, page, pages, finishes, opened, quote=""):
            return f"book\t/mnt/us/documents/{name}\tT\tA\t0\t0\t0\t{page}\t{pages}\t{finishes}\t1\t{opened}\t{quote}\n"
        now = 10_000_000
        stock = "".join(f"# S{s}\n" + "".join(f"{s}-{i}\n" for i in range(25)) for s in range(8))
        got = er_app.parse_reading("stats\t1\t2\t3\nbook\tshort\n" + row("a", 0, 0, 0, 0) + row("b", 19, 100, 0, now)
            + row("c", 44, 100, 0, now) + row("d", 75, 100, 0, now, "So it goes.") + row("e", 76, 100, 0, now)
            + row("f", 100, 100, 1, now) + row("g", 100, 100, 2, now) + row("h", 50, 100, 0, now - 31 * 86400), stock, now)
        self.assertEqual([got[f"documents/{n}"]["status"] for n in "abcdefgh"], list(er_app.STATUS))
        self.assertEqual(got["documents/d"]["quote"], "So it goes.")
        self.assertEqual(got["documents/c"]["line"], "2-13")
        self.put("elegant-reader/state.tsv", row("old.epub", 30, 100, 0, 5).encode())
        self.assertEqual(self.app.state()["books"][0]["page"], 30)
        self.put("elegant-reader/state.tsv", row("old.epub", 31, 100, 0, 6).encode())
        self.put("elegant-reader/focus.txt", b"Emma\n")
        seen = self.app.reading()                            # the quick look an open page takes
        self.assertEqual((seen["books"]["documents/old.epub"]["page"], seen["focus"]), (31, ["Emma"]))


class Cached(unittest.TestCase):
    setUp, device, put = Folder.setUp, Folder.device, Folder.put
    make = staticmethod(er_mtp.FolderDevice)

    def test_the_catalogue_is_asked_once_and_dismissal_sticks(self):
        self.put("documents/a.epub", epub("Mort", "Terry Pratchett"))
        self.app.state()
        asked = []
        real = er_meta.lookup
        er_meta.lookup = lambda t, a: asked.append(t) or {"title": "Discworld, Book 4: Mort", "author": a, "sure": True}
        self.addCleanup(setattr, er_meta, "lookup", real)
        for _ in range(3):
            self.assertEqual(self.app.lookup("documents/a.epub")["match"]["title"], "Discworld, Book 4: Mort")
        self.assertEqual(asked, ["Mort"])
        self.app.dismiss("Mort", "Terry Pratchett")
        self.assertIsNone(self.app.lookup("documents/a.epub")["match"])

    def test_a_rewritten_book_is_known_by_its_new_name(self):
        """Even when the file keeps its size to the byte, and whatever the catalogue thinks of the name."""
        self.put("documents/a.epub", epub("Old Name", "A B"))
        self.put("extensions/elegant-reader/VERSION", b"0.43 Quasimodo")
        self.app.state()
        real = er_meta.lookup, er_meta.rewrite_epub
        self.addCleanup(lambda: (setattr(er_meta, "lookup", real[0]), setattr(er_meta, "rewrite_epub", real[1])))
        er_meta.lookup = lambda t, a: {"title": "Series, Book 1: " + t, "author": a, "sure": True}
        def same_size(old, new, title, author):
            data = epub(title, author)
            with open(new, "wb") as f:
                f.write(data)
        er_meta.rewrite_epub = same_size
        self.assertEqual(self.app.lookup("documents/a.epub")["match"]["title"], "Series, Book 1: Old Name")
        size = os.path.getsize(f"{self.k}/documents/a.epub")
        out = self.app.retitle([{"path": "documents/a.epub", "title": "New Name", "author": "A B"}])
        self.assertEqual(os.path.getsize(f"{self.k}/documents/a.epub"), size)
        self.assertIn("New Name", [b["title"] for b in out["books"]])
        self.assertIsNone(self.app.lookup("documents/a.epub")["match"])        # you chose it: not asked again
        self.assertEqual(sum(k.startswith("documents/a.epub:") for k in self.app._load("books.json")), 1)

    def test_protection_is_checked_a_little_at_a_time(self):
        self.put("documents/a.epub", epub("A", "A"))
        books = len(self.app.state()["books"])
        self.assertEqual(self.app.protected(seconds=-1)["left"], books)
        self.assertEqual(self.app.protected()["left"], 0)


class Away(unittest.TestCase):
    setUp, device, put = Folder.setUp, Folder.device, Folder.put
    make = staticmethod(er_mtp.FolderDevice)

    def test_the_last_list_is_kept_for_when_the_kindle_is_gone(self):
        self.put("documents/a.epub", epub("Remembered", "A"))
        seen = self.app.state()
        self.app.device.connect = lambda: False
        self.assertEqual(self.app.shelf()["books"], seen["books"])
        with self.assertRaises(er_app.DeviceError):
            self.app.state()


class Release(unittest.TestCase):
    def test_the_app_accepts_every_file_in_the_release(self):
        with open(os.path.join(er_app.HERE, "..", "release", "manifest.json"), encoding="utf-8") as f:
            self.assertEqual(set(json.load(f)["app"]), set(er_app.APP_FILES))

    def test_the_newest_commit_is_read_from_gits_list(self):
        sha = "b36a34aaa06a6c1855cddd1b162239eeec845bc7"
        refs = f"001e# service=git-upload-pack\n00000159{sha} HEAD\x00caps\n003d{sha} refs/heads/main\n0000"
        self.assertEqual(er_app.newest_commit(refs.encode()), sha)
        self.assertIsNone(er_app.newest_commit(b"nothing here"))


class Series(unittest.TestCase):
    @staticmethod
    def found(**extra):
        return lambda params: {"docs": [dict(title="Mort", author_name=["Terry Pratchett"], edition_count=9, **extra)]}

    def test_a_volume_is_proposed_with_its_series(self):
        got = er_meta.lookup("Mort", "Terry Pratchett", self.found(series_name=["Discworld"], series_position=["4"]))
        self.assertEqual(got["title"], "Discworld, Book 4: Mort")

    def test_a_title_already_in_series_form_keeps_it(self):
        for was in ("Discworld, Book 4: Mort", "Mort (Discworld, Book 4)"):
            self.assertEqual(er_meta.lookup(was, "Terry Pratchett", self.found())["title"], "Discworld, Book 4: Mort")
        self.assertEqual(er_meta.lookup("Mort", "Terry Pratchett", self.found())["title"], "Mort")

    def test_a_volume_and_its_plain_copy_are_duplicates(self):
        a = {"title": "Discworld, Book 4: Mort", "author": "Terry Pratchett"}
        self.assertTrue(er_meta.same_book(a, {"title": "Mort", "author": "T. Pratchett"}))


class Duplicates(unittest.TestCase):
    @staticmethod
    def groups(*books):
        got = er_meta.duplicates([{"title": t, "author": a, "size": i} for i, (t, a) in enumerate(books)])
        return [[b["size"] for b in g] for g in got]

    def test_copies_of_one_book(self):
        self.assertEqual(self.groups(("The Laws of Human Nature", "Robert Greene"),
                                     ("Laws of human nature (Penguin)", "Greene, Robert"),
                                     ("The Laws of Human Nature: A Guide", "R. Greene")), [[2, 1, 0]])

    def test_different_books_stay_apart(self):
        self.assertEqual(self.groups(("Dune: Messiah", "Frank Herbert"), ("Dune: Children", "Frank Herbert"),
                                     ("History, Vol. 1", "A B"), ("History, Vol. 2", "A B"),
                                     ("Poems", "John Keats"), ("Poems", "Emily Dickinson")), [])


@unittest.skipUnless(os.environ.get("ER_LIBMTP"), "needs the stand-in libmtp")
class Mtp(Folder):
    """The same, through the ctypes code."""
    def device(self):
        os.environ["FAKE_KINDLE"] = self.k
        return er_mtp.MtpDevice()


class TestWifiSync(unittest.TestCase):
    """The app against the Kindle's own server, built for this computer and run over a folder."""
    PORT = 18737

    @classmethod
    def setUpClass(cls):
        src = os.path.join(os.path.dirname(__file__), "../../src/wifisync.c")
        cls.bin = os.path.join(TMP, "wifi-sync")
        subprocess.run(["cc", "-O1", "-Wall", "-o", cls.bin, src], check=True, capture_output=True)

    def setUp(self):
        self.root = tempfile.mkdtemp(dir=TMP)
        for path, data in (("documents/old.epub", epub("Emma", "Jane Austen")), ("system/secret", b"no"),
                           ("extensions/elegant-reader/VERSION", b"1.0\n"), ("extensions/elegant-reader/elegant-reader", b"r")):
            os.makedirs(os.path.dirname(f"{self.root}/{path}"), exist_ok=True)
            with open(f"{self.root}/{path}", "wb") as f:
                f.write(data)
        self.server = subprocess.Popen([self.bin, self.root, str(self.PORT), "60"], stdout=subprocess.PIPE, text=True)
        self.addCleanup(lambda: (self.server.kill(), self.server.wait(), self.server.stdout.close()))
        first = self.server.stdout.readline()
        self.assertTrue(first.startswith("code "), first)
        self.code = first.split()[1]
        self.device = er_mtp.WifiDevice("127.0.0.1", self.code, self.PORT)

    def test_reads_writes_and_deletes_like_the_cable(self):
        self.assertTrue(self.device.connect())
        self.assertGreater(self.device.free(), 0)
        self.assertEqual([e["name"] for e in self.device.listdir("")], ["documents", "elegant-reader", "extensions"])
        local = os.path.join(TMP, "wifi-local")
        with open(local, "wb") as f:
            f.write(b"x" * 200000)
        self.device.write(local, "documents/New Folder/A book & more.epub")
        self.device.write(local, "documents/New Folder/A book & more.epub")
        self.assertTrue(self.device.read("documents/New Folder/A book & more.epub", local + "2"))
        self.assertEqual(os.path.getsize(local + "2"), 200000)
        self.device.remove("documents/New Folder/A book & more.epub")
        self.assertEqual(self.device.listdir("documents/New Folder"), [])
        lines = []
        while "changed" not in lines:
            lines.append(self.server.stdout.readline().strip())
        self.assertIn("connected", lines)

    def test_goes_nowhere_else_and_needs_the_code(self):
        self.assertFalse(er_mtp.WifiDevice("127.0.0.1", "000000" if self.code != "000000" else "111111", self.PORT).connect())
        for bad in ("system/secret", "documents/../system/secret", "extensions/other", "documents//x"):
            with self.assertRaises(er_mtp.DeviceError):
                self.device._ask("GET", "get", bad)
        for top in ("documents", "elegant-reader", "extensions/elegant-reader"):
            with self.assertRaises(er_mtp.DeviceError):
                self.device._ask("POST", "delete", top)
        self.assertTrue(os.path.exists(f"{self.root}/documents/old.epub"))

    def test_says_why_it_could_not_connect(self):
        wrong = er_mtp.WifiDevice("127.0.0.1", "abcdef", self.PORT)
        self.assertFalse(wrong.connect())
        self.assertIn("403", wrong.why)
        shut = er_mtp.WifiDevice("127.0.0.1", self.code, 1)
        self.assertFalse(shut.connect())
        self.assertIn("ConnectionRefusedError", shut.why)

    def test_it_closes_after_ten_wrong_codes(self):
        wrong = er_mtp.WifiDevice("127.0.0.1", "abcdef", self.PORT)
        for _ in range(10):
            wrong.connect()
        self.assertEqual(self.server.wait(timeout=5), 0)

    def test_the_app_uses_it_when_there_is_no_cable(self):
        home, was = tempfile.mkdtemp(dir=TMP), er_app.HOME
        er_app.HOME = home
        os.environ["ER_SYNC_PORT"] = str(self.PORT)
        self.addCleanup(lambda: (setattr(er_app, "HOME", was), os.environ.pop("ER_SYNC_PORT")))
        app = er_app.Companion(er_mtp.FolderDevice(f"{self.root}/not-plugged-in"))
        self.assertEqual(app.wifi(), {"need_code": True})
        app.wifi(self.code, "127.0.0.1")
        shelf = app.state()
        self.assertTrue(shelf["wifi"])
        self.assertEqual([b["title"] for b in shelf["books"]], ["Emma"])


class TestKindleUpdater(unittest.TestCase):
    """kindle/extensions/elegant-reader/update.sh, against a release on disk."""
    APP = "extensions/elegant-reader"

    def release(self, files, version="2.0 New"):
        top = tempfile.mkdtemp(dir=TMP)
        files = {f"{self.APP}/VERSION": version.encode() + b"\n", **files}
        for path, data in files.items():
            os.makedirs(os.path.dirname(f"{top}/{path}"), exist_ok=True)
            with open(f"{top}/{path}", "wb") as f:
                f.write(data)
        with open(f"{top}/manifest.json", "w") as f:
            json.dump({"version": version, "notes": "x", "files": {p: hashlib.sha256(d).hexdigest() for p, d in files.items()},
                       "app": {"a.py": "0" * 64}}, f, indent=1)
        return top

    def run_it(self, root, release, env={}):
        script = os.path.join(os.path.dirname(__file__), "../../kindle/extensions/elegant-reader/update.sh")
        return subprocess.run(["sh", script, root], env={**os.environ, "BASE": f"file://{release}", **env},
                              capture_output=True, text=True)

    def kindle(self):
        root = tempfile.mkdtemp(dir=TMP)
        os.makedirs(f"{root}/{self.APP}")
        for name, data in (("VERSION", "1.0 Old\n"), ("elegant-reader", "old")):
            with open(f"{root}/{self.APP}/{name}", "w") as f:
                f.write(data)
        return root

    def read(self, path):
        with open(path) as f:
            return f.read()

    def test_installs_keeps_the_old_one_and_then_has_nothing_to_do(self):
        root, release = self.kindle(), self.release({f"{self.APP}/elegant-reader": b"new"})
        done = self.run_it(root, release)
        self.assertEqual(done.returncode, 0, done.stdout)
        self.assertEqual(self.read(f"{root}/{self.APP}/elegant-reader"), "new")
        self.assertEqual(self.read(f"{root}/{self.APP}/elegant-reader.old"), "old")
        self.assertTrue(os.path.exists(f"{root}/{self.APP}/trial"))
        self.assertEqual(self.run_it(root, release).returncode, 2)

    def stubborn(self, rule):
        """An mv that refuses as a Kindle's storage might: rule is a shell test on the destination, $d."""
        d = tempfile.mkdtemp(dir=TMP)
        with open(f"{d}/mv", "w") as f:
            f.write(f'#!/bin/sh\nfor d; do :; done\nif {rule}; then echo "mv: cannot move: Device or resource busy" >&2; exit 1; fi\nexec /bin/mv "$@"\n')
        os.chmod(f"{d}/mv", 0o755)
        return {"PATH": f"{d}:{os.environ['PATH']}"}

    def test_a_file_that_cannot_be_written_over_is_moved_aside_first(self):
        root, release = self.kindle(), self.release({f"{self.APP}/elegant-reader": b"new"})
        done = self.run_it(root, release, self.stubborn('[ -e "$d" ]'))
        self.assertEqual(done.returncode, 0, done.stdout)
        self.assertEqual(self.read(f"{root}/{self.APP}/elegant-reader"), "new")
        self.assertFalse(os.path.exists(f"{root}/{self.APP}/elegant-reader.was"))

    def test_when_it_truly_cannot_write_it_says_which_and_why(self):
        root, release = self.kindle(), self.release({f"{self.APP}/elegant-reader": b"new"})
        done = self.run_it(root, release, self.stubborn('[ "${d##*/}" = elegant-reader ]'))
        self.assertEqual(done.returncode, 1)
        self.assertIn("Could not write elegant-reader.", done.stdout)
        self.assertIn("busy", self.read(f"{root}/elegant-reader/update-log.txt"))
        self.assertFalse(os.path.exists(f"{root}/{self.APP}/trial"))

    def test_a_refused_library_shortcut_does_not_stop_the_update(self):
        root = self.kindle()
        release = self.release({f"{self.APP}/elegant-reader": b"new", "documents/elegant-reader.sh": b"# Name: new"})
        done = self.run_it(root, release, self.stubborn('[ "${d##*/}" = elegant-reader.sh ]'))
        self.assertEqual(done.returncode, 0, done.stdout)
        self.assertEqual(self.read(f"{root}/{self.APP}/elegant-reader"), "new")
        self.assertEqual(self.read(f"{root}/{self.APP}/VERSION"), "2.0 New\n")

    def test_a_damaged_or_straying_release_changes_nothing(self):
        damaged = self.release({f"{self.APP}/elegant-reader": b"new"})
        with open(f"{damaged}/{self.APP}/elegant-reader", "wb") as f:
            f.write(b"torn")
        straying = self.release({f"{self.APP}/elegant-reader": b"new", "system/oops": b"x"})
        for release in (damaged, straying, "/nowhere"):
            root = self.kindle()
            self.assertEqual(self.run_it(root, release).returncode, 1)
            self.assertEqual(self.read(f"{root}/{self.APP}/elegant-reader"), "old")
            self.assertEqual(self.read(f"{root}/{self.APP}/VERSION"), "1.0 Old\n")


class Pictures(unittest.TestCase):
    def test_only_oversized_pictures_are_shrunk(self):
        def png(w, h):
            return b"\x89PNG\r\n\x1a\n" + b"\0\0\0\rIHDR" + w.to_bytes(4, "big") + h.to_bytes(4, "big") + b"x" * 500
        asked = []

        def resize(data, suffix, longest):
            asked.append(longest)
            return b"small"
        with tempfile.TemporaryDirectory() as d:
            book, out = os.path.join(d, "a.epub"), os.path.join(d, "b.epub")
            with zipfile.ZipFile(book, "w") as z:
                z.writestr("mimetype", "application/epub+zip")
                z.writestr("big.png", png(3000, 4000))
                z.writestr("fine.png", png(800, 600))
            self.assertTrue(er_meta.shrink_pictures(book, out, resize))
            self.assertEqual(asked, [1429])
            with zipfile.ZipFile(out) as z:
                self.assertEqual(z.read("big.png"), b"small")
                self.assertEqual(z.read("fine.png"), png(800, 600))
            with zipfile.ZipFile(book, "w") as z:
                z.writestr("fine.png", png(800, 600))
            self.assertFalse(er_meta.shrink_pictures(book, out, resize))


if __name__ == "__main__":
    unittest.main()
