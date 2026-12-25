#!/bin/bash
# Used by the "Add Library" window of CodeLite, after the user agreed to the list of downloads.
# It installs the libraries of one Xmake project into the home folder. It never needs the administrator password.
# Usage: install-library.sh PROJECT_FOLDER XMAKE_PROGRAM VCPKG_FOLDER|- completion|-
# "completion": also write compile_commands.json, for a project that is not the open one
# Lines that start with @@ are for CodeLite, everything else is shown to the user.
project=$1
xmake=$2
vcpkg=$3
here=$(dirname "$(readlink -f "$0")")

export PATH="$here/no-sudo:$PATH"
export SUDO_ASKPASS=/bin/false GIT_TERMINAL_PROMPT=0
export XMAKE_COLORTERM=nocolor XMAKE_THEME=plain XMAKE_STATS=n VCPKG_DISABLE_METRICS=1
# 3: CodeLite thinks that the program has ended when its error output is closed
exec 3>&2 2>&1 </dev/null

fail() {
  echo "@@failed $1"
  exit 1
}

cd "$project" || fail project

if [ "$vcpkg" != "-" ]; then
  if [ ! -x "$vcpkg/vcpkg" ]; then
    echo "@@step vcpkg"
    if [ ! -f "$vcpkg/bootstrap-vcpkg.sh" ]; then
      # git refuses a folder that is not empty, so nothing of the user can be lost
      git clone --depth 1 https://github.com/microsoft/vcpkg "$vcpkg" || fail vcpkg
    fi
    "$vcpkg/bootstrap-vcpkg.sh" -disableMetrics || fail vcpkg
  fi
  "$xmake" global --vcpkg="$vcpkg" >/dev/null || fail vcpkg
  export VCPKG_ROOT=$vcpkg
fi

# Xmake remembers where it found a library. That can be old, or outside of the lock of the AI
rm -f .xmake/*/*/cache/detect

echo "@@step install"
log=$(mktemp)
"$xmake" require --yes | tee "$log"
status=${PIPESTATUS[0]}
if [ "$status" -ne 0 ]; then
  # Xmake writes the reason into a file
  details=$(grep -o '/[^ ]*install\.txt' "$log" | tail -n 1)
  if [ -f "$details" ]; then
    echo
    echo "The last lines of $details:"
    tail -n 40 "$details"
  fi
  rm -f "$log"
  fail install
fi
rm -f "$log"

if [ "$4" == "completion" ]; then
  "$xmake" project --yes --kind=compile_commands || fail completion
fi
echo "@@done"
