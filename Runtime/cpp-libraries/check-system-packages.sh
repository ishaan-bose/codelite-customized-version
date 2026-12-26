#!/bin/bash
# Used by the "Add Library" window of CodeLite. It only reads.
# Usage: check-system-packages.sh [--missing-only] [--rpm|--pacman] PACKAGE...
# The names are the ones of Ubuntu, except after --rpm (Fedora, openSUSE) and --pacman (Arch): Rust libraries use these
# Prints:
#   missing: a b          the packages that are not installed
#   install: 7            how many packages apt would install (with everything that they need)
#   size: 1234 5678       the download, and the space on the disk (the second one in KB)
#   error: text           apt cannot install them
export LC_ALL=C
missing_only=
if [ "$1" == "--missing-only" ]; then
  missing_only=1
  shift
fi

case "$1" in
--rpm)
  shift
  missing=()
  for package in "$@"; do
    rpm -q --whatprovides "$package" >/dev/null 2>&1 || missing+=("$package")
  done
  echo "missing: ${missing[*]}"
  exit 0
  ;;
--pacman)
  shift
  mapfile -t missing < <(pacman -T "$@")
  echo "missing: ${missing[*]}"
  exit 0
  ;;
esac

if ! command -v apt-get >/dev/null || ! command -v dpkg-query >/dev/null; then
  echo "missing: $*"
  echo "error: no-apt"
  exit 0
fi

missing=()
for package in "$@"; do
  status=$(dpkg-query -W -f='${db:Status-Status}\n' "$package" 2>/dev/null | head -n 1)
  [ "$status" == "installed" ] || missing+=("$package")
done
echo "missing: ${missing[*]}"
[ ${#missing[@]} -eq 0 ] || [ -n "$missing_only" ] && exit 0

if ! plan=$(apt-get -s install "${missing[@]}" 2>&1); then
  echo "error: $(echo "$plan" | grep '^E:' | head -n 1 | cut -c4-)"
  exit 0
fi
# Inst name [old version] (new version ...
mapfile -t list < <(echo "$plan" | sed -n -E 's/^Inst ([^ ]+) (\[[^]]*\] )?\(([^ ]+) .*/\1=\3/p')
echo "install: ${#list[@]}"
[ ${#list[@]} -eq 0 ] ||
  apt-cache show "${list[@]}" 2>/dev/null | awk '/^Size:/ {s += $2} /^Installed-Size:/ {i += $2} END {printf "size: %d %d\n", s, i}'
