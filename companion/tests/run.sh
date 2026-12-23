#!/bin/sh
# Needs libmtp-dev for the header. ASan is not used: Python loads the stand-in library.
set -e
cd "$(dirname "$0")/.."
so=$(mktemp -d)/fake_libmtp.so
cc -shared -fPIC -Wall -Wextra tests/fake_libmtp.c -o "$so"
ER_LIBMTP="$so" python3 -B tests/test_companion.py
