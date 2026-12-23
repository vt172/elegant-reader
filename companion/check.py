#!/usr/bin/env python3
"""Can this computer talk to the Kindle? Writes one tiny file, reads it back and removes it."""
import os
import sys
import tempfile

from er_mtp import DeviceError, open_device


def main():
    try:
        kindle = open_device()
        if not kindle.connect():
            sys.exit("No Kindle found. Plug it in, unlock it, quit OpenMTP, then run this again.")
        print("Found the Kindle.")
        print("Top folders:", ", ".join(e["name"] for e in kindle.listdir("") if e["dir"]))
        with tempfile.TemporaryDirectory() as tmp:
            out, back = os.path.join(tmp, "out"), os.path.join(tmp, "back")
            with open(out, "w") as f:
                f.write("hello\n")
            kindle.write(out, "documents/elegant-check.txt")
            kindle.read("documents/elegant-check.txt", back)
            same = open(back).read() == "hello\n"
            kindle.remove("documents/elegant-check.txt")
        print("Write, read and delete:", "all worked." if same else "the file came back different.")
        kindle.close()
    except DeviceError as e:
        sys.exit(str(e))


if __name__ == "__main__":
    main()
