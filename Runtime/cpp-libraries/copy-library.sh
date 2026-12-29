#!/bin/bash
# Used by the "Add Library" window of CodeLite for small libraries that are copied into the project, after the user agreed
# to the download. It never needs the administrator password, and runs nothing of the library.
# Usage: copy-library.sh download FOLDER (URL PATH SHA256)...
#        copy-library.sh copy FOLDER PROJECT DESTINATION
# download  Put the files into FOLDER, which belongs to CodeLite. A file that is there already is not downloaded again
# copy      Copy FOLDER to PROJECT/DESTINATION. Files that are there already stay as they are: the user can have changed
#           them. When the AI is on for the project, this runs in its lock: a link that an AI made cannot lead out of it
# Lines that start with @@ are for CodeLite, everything else is shown to the user.
what=$1
folder=$2
shift 2
# 3: CodeLite thinks that the program has ended when its error output is closed
# Windows: CodeLite starts this with the bash of MSYS2, see clWindowsTools
[ -n "$WINDIR" ] && PATH="/ucrt64/bin:/usr/bin:$PATH"
exec 3>&2 2>&1 </dev/null

is_good() { [ -f "$1" ] && echo "$2  $1" | sha256sum --check --status; }

fetch() {
  if command -v curl >/dev/null; then
    curl --fail --silent --show-error --location --proto '=https' --retry 2 --output "$2" "$1"
  elif command -v wget >/dev/null; then
    wget --no-verbose --https-only --tries=3 --output-document="$2" "$1"
  else
    python3 -c 'import sys, urllib.request; urllib.request.urlretrieve(sys.argv[1], sys.argv[2])' "$1" "$2"
  fi
}

case "$what" in
download)
  echo "@@step files"
  while [ $# -ge 3 ]; do
    file=$folder/$2
    if ! is_good "$file" "$3"; then
      echo "$1"
      mkdir -p "$(dirname "$file")" && fetch "$1" "$file.part" || exit 1
      if ! is_good "$file.part" "$3"; then
        rm -f "$file.part"
        echo "This file is not the expected one, so it is not used."
        exit 1
      fi
      mv -f "$file.part" "$file" || exit 1
    fi
    shift 3
  done
  ;;
copy)
  cd "$1" || exit 1
  while IFS= read -r -d '' file; do
    file=${file#./}
    if [ ! -e "$2/$file" ]; then
      mkdir -p "$(dirname "$2/$file")" && cp "$folder/$file" "$2/$file" || exit 1
    fi
  done < <(cd "$folder" && find . -type f ! -name '*.part' -print0)
  echo "Copied into $2"
  ;;
*)
  exit 1
  ;;
esac
echo "@@done"
