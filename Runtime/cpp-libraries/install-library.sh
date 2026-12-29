#!/bin/bash
# Used by CodeLite after the user agreed to the list of downloads: by the "Add Library" window, and before a build.
# It installs the libraries of one Xmake project into the home folder. It never needs the administrator password.
# Usage: install-library.sh PROJECT_FOLDER XMAKE_PROGRAM VCPKG_FOLDER|- libraries|build|libraries+completion|completion
# "build": the libraries, and the text goes into the Build tab, without the lines that start with @@
# "completion": write compile_commands.json, for a project that is not the open one
# When the AI is on for a project, this runs outside of its lock, so PROJECT_FOLDER is then a folder of CodeLite and never
# the project: see clXmake::GetInstallCommand()
# Lines that start with @@ are for CodeLite, everything else is shown to the user.
project=$1
xmake=$2
vcpkg=$3
what=$4
# Windows: CodeLite starts this with the bash of MSYS2, see clWindowsTools
[ -n "$WINDIR" ] && PATH="/ucrt64/bin:/usr/bin:$PATH"
here=$(dirname "$(readlink -f "$0")")

export PATH="$here/no-sudo:$PATH"
export SUDO_ASKPASS=/bin/false GIT_TERMINAL_PROMPT=0
export XMAKE_COLORTERM=nocolor XMAKE_THEME=plain XMAKE_STATS=n VCPKG_DISABLE_METRICS=1
# 3: CodeLite thinks that the program has ended when its error output is closed
exec 3>&2 2>&1 </dev/null

tell() { [ "$what" == "build" ] || echo "@@$1"; }

fail() {
  tell "failed $1"
  exit 1
}

cd "$project" || fail project
if [ -n "$WINDIR" ]; then
  # g++ of MinGW and not the compiler of Microsoft, also for the programs that vcpkg builds for itself
  export VCPKG_DEFAULT_TRIPLET=x64-mingw-static VCPKG_DEFAULT_HOST_TRIPLET=x64-mingw-static
  "$xmake" config --yes -p mingw -a x86_64 --mingw="$(cygpath -m /ucrt64)" >/dev/null || fail project
fi
installed=.xmake/codelite-installed
rm -f "$installed"

if [ "$vcpkg" != "-" ]; then
  if [ ! -x "$vcpkg/vcpkg" ]; then
    tell "step vcpkg"
    if [ ! -f "$vcpkg/bootstrap-vcpkg.sh" ]; then
      # git refuses a folder that is not empty, so nothing of the user can be lost
      git clone --depth 1 https://github.com/microsoft/vcpkg "$vcpkg" || fail vcpkg
    fi
    "$vcpkg/bootstrap-vcpkg.sh" -disableMetrics || fail vcpkg
  fi
  "$xmake" global --vcpkg="$vcpkg" >/dev/null || fail vcpkg
  export VCPKG_ROOT=$vcpkg
fi

if [ "$what" != "completion" ]; then
  # Xmake remembers where it found a library. That can be old, or outside of the lock of the AI
  rm -f .xmake/*/*/cache/detect

  tell "step install"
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
fi

if [[ "$what" == *completion ]]; then
  "$xmake" project --yes --kind=compile_commands || fail completion
fi
mkdir -p .xmake && : >"$installed"
tell "done"
