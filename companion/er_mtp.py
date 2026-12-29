"""The Kindle's storage, reached by path. MtpDevice uses libmtp; FolderDevice is a plain folder (tests)."""
import contextlib
import ctypes as C
import http.client
import os
import shutil
import socket
import sys
import time
import urllib.parse

ROOT = 0xFFFFFFFF


class DeviceError(Exception):
    pass


class _File(C.Structure):
    pass


_File._fields_ = [("item_id", C.c_uint32), ("parent_id", C.c_uint32), ("storage_id", C.c_uint32),
                  ("filename", C.c_void_p), ("filesize", C.c_uint64), ("modificationdate", C.c_long),
                  ("filetype", C.c_int), ("next", C.POINTER(_File))]


class _Storage(C.Structure):
    pass


_Storage._fields_ = [("id", C.c_uint32), ("StorageType", C.c_uint16), ("FilesystemType", C.c_uint16),
                     ("AccessCapability", C.c_uint16), ("MaxCapacity", C.c_uint64),
                     ("FreeSpaceInBytes", C.c_uint64), ("FreeSpaceInObjects", C.c_uint64),
                     ("StorageDescription", C.c_void_p), ("VolumeIdentifier", C.c_void_p),
                     ("next", C.POINTER(_Storage)), ("prev", C.POINTER(_Storage))]


class _Device(C.Structure):
    _fields_ = [("object_bitsize", C.c_uint8), ("params", C.c_void_p), ("usbinfo", C.c_void_p),
                ("storage", C.POINTER(_Storage))]


class _Raw(C.Structure):      # only its size matters: we hand the first one back to libmtp
    _fields_ = [("opaque", C.c_byte * 40)]


FOLDER, UNKNOWN = 0, 44


def _library():
    names = [os.environ.get("ER_LIBMTP"), "/opt/homebrew/lib/libmtp.dylib", "/usr/local/lib/libmtp.dylib",
             "libmtp.so.9"]
    for name in names:
        if not name:
            continue
        try:
            return C.CDLL(name)
        except OSError:
            pass
    raise DeviceError("libmtp is not installed. In Terminal: brew install libmtp")


class Base:
    """Paths are '/'-separated from the top of the Kindle's storage."""
    _seen = None

    @contextlib.contextmanager
    def batch(self):
        """Within a batch each folder is asked for once. Listing is the slow part of the cable:
        without this, sending n books into one folder lists it n times."""
        if self._seen is not None:
            yield
            return
        self._seen = {}
        try:
            yield
        finally:
            self._seen = None

    def children(self, parent):
        if self._seen is None:
            return self._children(parent)
        key = parent["id"] if parent else None
        if key not in self._seen:
            self._seen[key] = {e["name"].lower(): e for e in self._children(parent)}
        return list(self._seen[key].values())

    def _child(self, parent, name):
        if self._seen is None:
            return next((e for e in self._children(parent) if e["name"].lower() == name.lower()), None)
        key = parent["id"] if parent else None
        if key not in self._seen:
            self.children(parent)
        return self._seen[key].get(name.lower())

    def _note(self, parent, entry):
        if self._seen is not None:
            key = parent["id"] if parent else None
            if key in self._seen:
                self._seen[key][entry["name"].lower()] = entry

    def _forget(self, parent, entry):
        self._delete(entry)
        if self._seen is not None:
            self._seen.get(parent["id"] if parent else None, {}).pop(entry["name"].lower(), None)

    def _find(self, path):
        """(the folder holding path, the entry at path); the entry is None if it is not there."""
        parts = [p for p in path.split("/") if p]
        parent = found = None
        for i, part in enumerate(parts):
            found = self._child(parent, part)
            if not found or i == len(parts) - 1:
                break
            parent = found
        return parent, found

    def entry(self, path):
        return self._find(path)[1]

    def listdir(self, path):
        if not path.strip("/"):
            return self.children(None)
        e = self.entry(path)
        return self.children(e) if e and e["dir"] else []

    def read(self, path, local):
        e = self.entry(path)
        if not e or e["dir"]:
            return False
        self._get(e, local)
        return True

    def write(self, local, path):
        """Put a local file at path, replacing what is there."""
        folder, _, name = path.strip("/").rpartition("/")
        os.stat(local)                       # never delete for a file that is no longer there
        parent = self.makedirs(folder)
        old = self._child(parent, name)
        if old:
            self._forget(parent, old)
        self._note(parent, self._put(local, parent, name))

    def remove(self, path):
        parent, e = self._find(path)
        if e:
            self._forget(parent, e)

    def makedirs(self, path):
        parent = None
        for part in [p for p in path.split("/") if p]:
            found = self._child(parent, part)
            if not found or not found["dir"]:
                found = self._mkdir(parent, part)
                self._note(parent, found)
            parent = found
        return parent


class MtpDevice(Base):
    def __init__(self):
        L = self.L = _library()
        L.LIBMTP_Init.restype = None
        L.LIBMTP_Detect_Raw_Devices.argtypes = [C.POINTER(C.POINTER(_Raw)), C.POINTER(C.c_int)]
        L.LIBMTP_Open_Raw_Device_Uncached.argtypes = [C.POINTER(_Raw)]
        L.LIBMTP_Open_Raw_Device_Uncached.restype = C.POINTER(_Device)
        L.LIBMTP_Release_Device.argtypes = [C.POINTER(_Device)]
        L.LIBMTP_Get_Storage.argtypes = [C.POINTER(_Device), C.c_int]
        L.LIBMTP_Get_Files_And_Folders.argtypes = [C.POINTER(_Device), C.c_uint32, C.c_uint32]
        L.LIBMTP_Get_Files_And_Folders.restype = C.POINTER(_File)
        L.LIBMTP_destroy_file_t.argtypes = [C.POINTER(_File)]
        L.LIBMTP_Get_File_To_File.argtypes = [C.POINTER(_Device), C.c_uint32, C.c_char_p, C.c_void_p, C.c_void_p]
        L.LIBMTP_Send_File_From_File.argtypes = [C.POINTER(_Device), C.c_char_p, C.POINTER(_File), C.c_void_p, C.c_void_p]
        L.LIBMTP_Delete_Object.argtypes = [C.POINTER(_Device), C.c_uint32]
        L.LIBMTP_Create_Folder.argtypes = [C.POINTER(_Device), C.c_char_p, C.c_uint32, C.c_uint32]
        L.LIBMTP_Create_Folder.restype = C.c_uint32
        L.LIBMTP_Clear_Errorstack.argtypes = [C.POINTER(_Device)]
        L.LIBMTP_Init()
        self.dev = None

    def connect(self):
        """True when a device is open and answering."""
        if self.dev and self.L.LIBMTP_Get_Storage(self.dev, 0) == 0:
            return True
        self.close()
        raw, n = C.POINTER(_Raw)(), C.c_int(0)
        if self.L.LIBMTP_Detect_Raw_Devices(C.byref(raw), C.byref(n)) != 0 or n.value < 1:
            return False
        dev = self.L.LIBMTP_Open_Raw_Device_Uncached(raw)
        if not dev:
            return False
        self.dev = dev
        if self.L.LIBMTP_Get_Storage(dev, 0) != 0 or not dev.contents.storage:
            self.close()
            return False
        return True

    def close(self):
        if self.dev:
            self.L.LIBMTP_Release_Device(self.dev)
            self.dev = None

    def free(self):
        return self.dev.contents.storage.contents.FreeSpaceInBytes

    def _storage(self):
        return self.dev.contents.storage.contents.id

    def _check(self, ok, what):
        if not ok:
            self.L.LIBMTP_Clear_Errorstack(self.dev)
            raise DeviceError(f"The Kindle refused to {what}. Unplug it, plug it in again and retry.")

    def _children(self, parent):
        node = self.L.LIBMTP_Get_Files_And_Folders(self.dev, self._storage(), parent["id"] if parent else ROOT)
        out = []
        while node:
            f = node.contents
            out.append({"id": f.item_id, "name": C.string_at(f.filename).decode("utf-8", "replace"),
                        "dir": f.filetype == FOLDER, "size": f.filesize})
            # take the address as a number now: f.next lives inside the entry we are about to free
            following = C.cast(f.next, C.c_void_p).value
            self.L.LIBMTP_destroy_file_t(node)
            node = C.cast(C.c_void_p(following), C.POINTER(_File))
        return out

    def _get(self, e, local):
        self._check(self.L.LIBMTP_Get_File_To_File(self.dev, e["id"], local.encode(), None, None) == 0,
                    f"give back {e['name']}")

    def _put(self, local, parent, name):
        libc = C.CDLL(None)
        libc.strdup.restype = C.c_void_p
        meta = _File(parent_id=parent["id"] if parent else 0, storage_id=self._storage(),
                     filename=libc.strdup(name.encode()), filesize=os.path.getsize(local), filetype=UNKNOWN)
        self._check(self.L.LIBMTP_Send_File_From_File(self.dev, local.encode(), C.byref(meta), None, None) == 0,
                    f"accept {name}")
        return {"id": meta.item_id, "name": name, "dir": False, "size": meta.filesize}

    def _delete(self, e):
        self._check(self.L.LIBMTP_Delete_Object(self.dev, e["id"]) == 0, f"delete {e['name']}")

    def _mkdir(self, parent, name):
        new = self.L.LIBMTP_Create_Folder(self.dev, name.encode(), parent["id"] if parent else 0, self._storage())
        self._check(new, f"create the folder {name}")
        return {"id": new, "name": name, "dir": True, "size": 0}


class FolderDevice(Base):
    def __init__(self, top):
        self.top = top

    def connect(self):
        return os.path.isdir(self.top)

    def close(self):
        pass

    def free(self):
        return shutil.disk_usage(self.top).free

    def _children(self, parent):
        at = parent["id"] if parent else self.top
        return [{"id": e.path, "name": e.name, "dir": e.is_dir(), "size": 0 if e.is_dir() else e.stat().st_size}
                for e in sorted(os.scandir(at), key=lambda e: e.name)]

    def _get(self, e, local):
        shutil.copyfile(e["id"], local)

    def _put(self, local, parent, name):
        path = os.path.join(parent["id"] if parent else self.top, name)
        shutil.copyfile(local, path)
        return {"id": path, "name": name, "dir": False, "size": os.path.getsize(path)}

    def _delete(self, e):
        os.remove(e["id"])

    def _mkdir(self, parent, name):
        path = os.path.join(parent["id"] if parent else self.top, name)
        os.mkdir(path)
        return {"id": path, "name": name, "dir": True, "size": 0}


SYNC_PORT = 8737


def find_kindles(port=SYNC_PORT, wait=1.0):
    """Ask the network who has its Sync screen open."""
    found = []
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        targets = ["255.255.255.255"]
        with contextlib.suppress(OSError), socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.connect(("192.0.2.1", 9))          # sends nothing: only asks which address we would use
            targets.append(probe.getsockname()[0].rsplit(".", 1)[0] + ".255")
        for target in targets:
            with contextlib.suppress(OSError):
                s.sendto(b"elegant-reader?", (target, port))
        end = time.monotonic() + wait
        while (left := end - time.monotonic()) > 0:
            s.settimeout(left)
            try:
                data, (address, _) = s.recvfrom(64)
            except OSError:
                break
            if data == b"elegant-reader" and address not in found:
                found.append(address)
    return found


class WifiDevice(Base):
    """The same storage, reached through the Kindle's Sync screen. An entry's id is its path."""
    def __init__(self, host, code, port=SYNC_PORT):
        self.host, self.code, self.port = host, code, port

    def _ask(self, method, what, path=None, body=None, into=None, wait=30):
        url = f"/{what}" + ("" if path is None else "?p=" + urllib.parse.quote(path))
        link = http.client.HTTPConnection(self.host, self.port, timeout=wait)
        try:
            headers = {"X-Code": self.code}
            if body is not None:
                headers["Content-Length"] = str(os.fstat(body.fileno()).st_size)
            link.request(method, url, body=body, headers=headers)
            answer = link.getresponse()
            if answer.status == 507:
                raise DeviceError("The Kindle has no room for that.")
            if answer.status != 200:
                raise DeviceError(f"The Kindle refused ({answer.status}). Close Sync on it and open it again.")
            if into:
                with open(into, "wb") as f:
                    shutil.copyfileobj(answer, f)
                    if answer.length:
                        raise DeviceError("The connection dropped part way. Try again.")
                return None
            return answer.read()
        except (OSError, http.client.HTTPException) as e:
            self.why = f"{type(e).__name__}: {e}"
            raise DeviceError("The Kindle stopped answering. Is Sync still open on it?")
        finally:
            link.close()

    def connect(self):
        self.why = ""
        try:
            self._free = int(self._ask("GET", "free", wait=3))
            return True
        except (DeviceError, ValueError) as e:
            self.why = self.why or str(e)            # the reason, for the log
            return False

    def close(self):
        pass

    def free(self):
        return self._free

    def _children(self, parent):
        at = parent["id"] if parent else ""
        out = []
        for line in self._ask("GET", "list", at).decode("utf-8", "replace").splitlines():
            kind, size, name = line.split("\t", 2)
            out.append({"id": f"{at}/{name}" if at else name, "name": name, "dir": kind == "d", "size": int(size)})
        return sorted(out, key=lambda e: e["name"])

    def _get(self, e, local):
        self._ask("GET", "get", e["id"], into=local, wait=120)

    def _put(self, local, parent, name):
        path = f"{parent['id']}/{name}" if parent else name
        with open(local, "rb") as f:
            self._ask("PUT", "put", path, body=f, wait=120)
        return {"id": path, "name": name, "dir": False, "size": os.path.getsize(local)}

    def _delete(self, e):
        self._ask("POST", "delete", e["id"])

    def _mkdir(self, parent, name):
        path = f"{parent['id']}/{name}" if parent else name
        self._ask("POST", "mkdir", path)
        return {"id": path, "name": name, "dir": True, "size": 0}


def open_device():
    fake = os.environ.get("ER_FAKE")
    if fake:
        return FolderDevice(fake)
    return MtpDevice()
