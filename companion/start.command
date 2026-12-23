#!/bin/sh
# Starts the companion app. First run installs what it needs with Homebrew.
cd "$(dirname "$0")" || exit 1
PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
if ! command -v brew >/dev/null; then
    echo "Homebrew is needed first: see https://brew.sh"
    exit 1
fi
command -v python3 >/dev/null || brew install python || exit 1
brew list libmtp >/dev/null 2>&1 || brew install libmtp || exit 1
export ER_LIBMTP="$(brew --prefix)/lib/libmtp.dylib"
if [ "$1" = "check" ]; then exec python3 -B check.py; fi
exec python3 -B er_app.py
