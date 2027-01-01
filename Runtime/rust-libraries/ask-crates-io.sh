#!/bin/bash
# Used by the "Add Library" window of CodeLite. It gets one page of crates.io, the official list of Rust libraries.
# Usage: ask-crates-io.sh ADDRESS
# crates.io wants a name for the program that asks. The request has nothing about the user or the project.
# Ubuntu has at least one of these programs, but not always the same one.
# Windows: CodeLite starts this with the bash of MSYS2, see clWindowsTools
[ -n "$WINDIR" ] && PATH="/ucrt64/bin:/usr/bin:$PATH"
agent="CodeLite editor"
if command -v curl >/dev/null; then
  exec curl --silent --show-error --fail --location --compressed --max-time 20 --user-agent "$agent" "$1"
elif command -v wget >/dev/null; then
  exec wget --quiet --tries=1 --timeout=20 --user-agent="$agent" --output-document=- "$1"
elif command -v python3 >/dev/null; then
  exec python3 -c '
import sys, urllib.request
request = urllib.request.Request(sys.argv[1], headers={"User-Agent": sys.argv[2]})
sys.stdout.buffer.write(urllib.request.urlopen(request, timeout=20).read())' "$1" "$agent"
fi
echo "curl is not installed" >&2
exit 1
