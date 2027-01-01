#!/bin/bash
# Used by the "Add Library" window of CodeLite, in a terminal that the user sees.
# CodeLite never runs sudo itself: the command is only written, and the user presses Enter (or changes it first).
# Usage: install-system-packages.sh [--rpm|--pacman|--msys2] PACKAGE...
# --msys2: Windows. These packages go into the MSYS2 of CodeLite, and no password is needed
# Windows: CodeLite starts this with the bash of MSYS2, see clWindowsTools
[ -n "$WINDIR" ] && PATH="/ucrt64/bin:/usr/bin:$PATH"
here=$(dirname "$(readlink -f "$0")")
system=()
command="sudo apt install"
case "$1" in
--rpm)
  system=("$1")
  shift
  command="sudo zypper install"
  command -v dnf >/dev/null && command="sudo dnf install"
  ;;
--pacman)
  system=("$1")
  shift
  command="sudo pacman -S --needed"
  ;;
--msys2)
  system=("$1")
  shift
  command="pacman -S --needed"
  ;;
esac
for package in "$@"; do
  case "$package" in
  *"("*) command+=" '$package'" ;;
  *) command+=" $package" ;;
  esac
done
if [ "${system[0]}" == "--msys2" ]; then
  echo "These packages are installed into MSYS2, which has its own folder. Press Enter to start."
  echo "No password is needed."
else
  echo "These packages are installed for the whole computer. Press Enter to start."
  echo "Then type your password (it stays invisible while you type)."
fi
echo
while read -e -r -p "$ " -i "$command" line; do
  eval "$line"
  if [ "$(bash "$here/check-system-packages.sh" --missing-only "${system[@]}" "$@")" == "missing: " ]; then
    echo
    echo "Done. CodeLite goes on by itself."
    exit 0
  fi
  echo
  echo "Not everything is installed yet. Press Enter to try again."
done
