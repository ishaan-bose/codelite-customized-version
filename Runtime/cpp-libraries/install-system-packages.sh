#!/bin/bash
# Used by the "Add Library" window of CodeLite, in a terminal that the user sees.
# CodeLite never runs sudo itself: the command is only written, and the user presses Enter (or changes it first).
# Usage: install-system-packages.sh PACKAGE...
here=$(dirname "$(readlink -f "$0")")
echo "These packages are installed for the whole computer. Press Enter to start."
echo "Then type your password (it stays invisible while you type)."
echo
while read -e -r -p "$ " -i "sudo apt install $*" line; do
  eval "$line"
  if [ "$("$here/check-system-packages.sh" --missing-only "$@")" == "missing: " ]; then
    echo
    echo "Done. CodeLite goes on by itself."
    exit 0
  fi
  echo
  echo "Not everything is installed yet. Press Enter to try again."
done
