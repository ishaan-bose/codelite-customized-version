#!/bin/bash
# Used by the "Add Library" window of CodeLite, in a terminal that the user sees.
# CodeLite never runs sudo itself: the command is only written, and the user presses Enter (or changes it first).
# Usage: install-system-packages.sh [--rpm|--pacman] PACKAGE...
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
esac
for package in "$@"; do
  case "$package" in
  *"("*) command+=" '$package'" ;;
  *) command+=" $package" ;;
  esac
done
echo "These packages are installed for the whole computer. Press Enter to start."
echo "Then type your password (it stays invisible while you type)."
echo
while read -e -r -p "$ " -i "$command" line; do
  eval "$line"
  if [ "$("$here/check-system-packages.sh" --missing-only "${system[@]}" "$@")" == "missing: " ]; then
    echo
    echo "Done. CodeLite goes on by itself."
    exit 0
  fi
  echo
  echo "Not everything is installed yet. Press Enter to try again."
done
