#!/bin/bash
# Used by CodeLite for Rust projects: by the "Add Library" window, and before a build. It never needs the administrator
# password.
# Usage: crates.sh CARGO check MANIFEST
#        crates.sh CARGO download|download-for-build FOLDER
#        crates.sh CARGO add MANIFEST online|offline [ARGUMENTS OF cargo add]...
# check     Print "@@rust 1.90.0", what "cargo metadata" knows about the project, and "@@complete" if every library is on this computer
# download  Download the libraries of FOLDER into the folder that all projects share (~/.cargo). When the AI is on for a
#           project, this runs outside of its lock. So FOLDER is always a small project that CodeLite wrote, see
#           clCrates::WriteDownloadProject(), and never the one of the user: an AI can have written that
# add       Change Cargo.toml and Cargo.lock. When it fails, both are as before
# Nothing here runs code of a project or of a library. It works from the folder "/", so that Cargo and Rustup do not
# read the settings in the folder of the project: these can start programs.
# Lines that start with @@ are for CodeLite, everything else is shown to the user.
cargo=$1
what=$2
place=$3
shift 3

export CARGO_TERM_COLOR=never CARGO_TERM_PROGRESS_WHEN=never GIT_TERMINAL_PROMPT=0
# Prefer versions that work with the installed Rust, as new projects do
export CARGO_RESOLVER_INCOMPATIBLE_RUST_VERSIONS=fallback
# 3: CodeLite thinks that the program has ended when its error output is closed
exec 3>&2 2>&1 </dev/null
cd / || exit 1

host() { "$cargo" -vV | sed -n 's/^host: //p'; }

is_complete() {
  "$cargo" metadata --offline --format-version 1 --filter-platform "$(host)" --manifest-path "$1" >/dev/null
}

case "$what" in
check)
  echo "@@rust $("$cargo" -V | cut -d ' ' -f 2)"
  "$cargo" metadata --offline --no-deps --format-version 1 --manifest-path "$place" || exit 1
  is_complete "$place" 2>/dev/null && echo "@@complete"
  echo "@@done"
  ;;
download | download-for-build)
  # The same file as install-library.sh for C++: CodeLite starts the build when it is there
  installed=$place/.xmake/codelite-installed
  rm -f "$installed"
  "$cargo" fetch --target "$(host)" --manifest-path "$place/Cargo.toml" || exit 1
  mkdir -p "$place/.xmake" && : >"$installed"
  # The text of the other one goes into the Build tab
  [ "$what" == "download-for-build" ] || echo "@@done"
  ;;
add)
  mode=$1
  shift
  [ "$mode" == "offline" ] && set -- --offline "$@"
  root=$("$cargo" locate-project --workspace --message-format plain --manifest-path "$place") || exit 1
  lock=$(dirname "$root")/Cargo.lock
  saved=$(mktemp -d) || exit 1
  # The Cargo.toml of a workspace can get the version, so it is kept too
  cp -p "$place" "$saved/member" && cp -p "$root" "$saved/root" || exit 1
  [ ! -f "$lock" ] || cp -p "$lock" "$saved/lock" || exit 1
  # With "offline", is_complete also finds a library that could not be downloaded
  if "$cargo" add --manifest-path "$place" "$@" && { [ "$mode" == "online" ] || is_complete "$place"; }; then
    echo "@@done"
  else
    cat "$saved/member" >"$place"
    cat "$saved/root" >"$root"
    if [ -f "$saved/lock" ]; then cat "$saved/lock" >"$lock"; else rm -f "$lock"; fi
  fi
  rm -rf "$saved"
  ;;
esac
