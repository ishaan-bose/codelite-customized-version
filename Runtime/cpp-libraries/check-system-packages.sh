#!/bin/bash
# Used by the "Add Library" window of CodeLite. It only reads.
# Usage: check-system-packages.sh [--missing-only] [--rpm|--pacman|--msys2] PACKAGE...
# The names are the ones of Ubuntu, except after --rpm (Fedora, openSUSE), --pacman (Arch) and --msys2 (Windows): Rust libraries use these
# Prints:
#   missing: a b          the packages that are not installed
#   install: 7            how many packages apt would install (with everything that they need)
#   size: 1234 5678       the download, and the space on the disk (the second one in KB)
#   error: text           apt cannot install them
# Windows: CodeLite starts this with the bash of MSYS2, see clWindowsTools
[ -n "$WINDIR" ] && PATH="/ucrt64/bin:/usr/bin:$PATH"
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
--msys2)
  shift
  mapfile -t missing < <(pacman -T "$@")
  echo "missing: ${missing[*]}"
  [ ${#missing[@]} -eq 0 ] || [ -n "$missing_only" ] && exit 0
  # Each line is the size of one package that pacman would download, also of those that are needed by these
  if ! plan=$(pacman -Sp --needed --print-format '%s' "${missing[@]}" 2>&1); then
    echo "error: $(echo "$plan" | head -n 1)"
    exit 0
  fi
  echo "$plan" | awk '/^[0-9]+$/ {n += 1; s += $1} END {printf "install: %d\nsize: %.0f 0\n", n, s}'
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
