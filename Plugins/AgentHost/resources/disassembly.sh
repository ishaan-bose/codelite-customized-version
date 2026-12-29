#!/bin/bash
# The assembly of one function of a built program, for "codelite-tools disassembly".
# Use: disassembly.sh <function> <first line> <program>...
# It only reads the programs, it never starts them. The first program that has the function is used
export WANTED=$1
first=$2
shift 2
per_answer=300

# "address|name" of all functions that match. C++ and Rust names are readable here
find_in() {
    nm -C --defined-only "$1" 2>/dev/null | awk '
    $2 ~ /^[tTwW]$/ {
        address = $1
        name = $0
        sub(/^[^ ]+ [^ ] /, "", name)
        sub(/::h[0-9a-f]+$/, "", name)
        wanted = ENVIRON["WANTED"]
        # The name without the arguments and without the types of a template
        base = name
        # Rust writes a method as <crate::Type>::method
        if (match(base, /^<[^<> ]+>::/)) base = substr(base, 2, RLENGTH - 4) substr(base, RLENGTH - 1)
        gsub(/\(anonymous namespace\)::/, "", base)
        while (gsub(/(::)?<[^<>]*>/, "", base)) { }
        sub(/\(.*$/, "", base)
        n = length(wanted)
        if (name == wanted || base == wanted) print "1|" address "|" name
        else if (length(base) > n && (substr(base, length(base) - n - 1) == "::" wanted || substr(base, length(base) - n) == " " wanted)) print "2|" address "|" name
    }' | sort -t'|' -k1,1 -k3 -u
}

program=
matches=
built=()
for candidate in "$@"; do
    [ -f "$candidate" ] || continue
    built+=("$candidate")
    found=$(find_in "$candidate")
    if [ -n "$found" ]; then
        program=$candidate
        matches=$found
        break
    fi
done
if [ "${#built[@]}" -eq 0 ]; then
    echo "There is no program at $1. Build it first: codelite-tools build"
    exit 1
fi

if [ -z "$matches" ]; then
    echo "There is no function with the name \"$WANTED\" in: ${built[*]}"
    if ! nm --defined-only "${built[0]}" 2>/dev/null | grep -q ' [tT] '; then
        echo "${built[0]} has no function names at all: the build removed them (Release builds of Xmake do that)."
        echo "Use the Debug build, or for Release add to the target in xmake.lua: set_strip(\"none\") and set_symbols(\"debug\"), then build."
        exit 1
    fi
    echo "An optimised build can put a small function into the function that calls it: ask for that one, or use the Debug build."
    similar=$(nm -C --defined-only "${built[0]}" 2>/dev/null | grep -i -F -- "${WANTED##*::}" | awk '$2 ~ /^[tTwW]$/' | cut -d' ' -f3- | sed 's/::h[0-9a-f]\{16\}$//' | head -20)
    if [ -n "$similar" ]; then
        echo "Similar names:"
        echo "$similar" | cut -c1-200
    fi
    exit 1
fi

# Only the best matches: the whole name before the end of a name
best=$(echo "$matches" | head -1 | cut -d'|' -f1)
chosen=$(echo "$matches" | awk -F'|' -v best="$best" '$1 == best')
count=$(echo "$chosen" | wc -l)
if [ "$count" -gt 1 ]; then
    echo "\"$WANTED\" matches $count functions. Ask again with one of these names, complete and in quotes:"
    echo "$chosen" | cut -d'|' -f3- | head -30 | cut -c1-300
    exit 1
fi

address=$(echo "$chosen" | cut -d'|' -f2)
echo "$(echo "$chosen" | cut -d'|' -f3-)  in  $program"
text=$(gdb -nx --batch -iex 'set auto-load off' -iex 'set debuginfod enabled off' \
    -ex 'set print asm-demangle on' -ex "disassemble /s 0x$address" "$program" 2>&1 |
    grep -v -e '^$' -e '^warning:' -e '^of file ' -e '^Use `info auto-load' | c++filt)
total=$(echo "$text" | wc -l)
last=$((first + per_answer - 1))
echo "$text" | sed -n "${first},${last}p" | cut -c1-200
if [ "$total" -gt "$last" ]; then
    echo "(lines $first to $last of $total. The rest: codelite-tools disassembly '$WANTED' $((last + 1)))"
fi
