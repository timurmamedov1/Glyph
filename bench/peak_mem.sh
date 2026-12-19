#!/bin/bash
# prints the peak memory (max rss) of running bench/closures.gl.
# GLYPH=path picks the binary, same as run_tests.sh. CLOSURES=N picks how
# many closures to make, in thousands (default 200)

cd "$(dirname "$0")/.."

glyph=${GLYPH:-./glyph}
closures=${CLOSURES:-200}

if [ ! -x "$glyph" ]; then
    echo "no $glyph binary, run make first"
    exit 1
fi

if ! [[ "$closures" =~ ^[0-9]+$ ]] || [ "$closures" -eq 0 ]; then
    echo "closure count has to be a positive whole number of thousands, got '$closures'"
    exit 1
fi

# glyph has no command line args, so the count gets patched into a temp copy
prog=$(mktemp)
trap 'rm -f "$prog"' EXIT
sed "s/^let n = [0-9]*;/let n = ${closures}000;/" bench/closures.gl > "$prog"
if ! grep -q "^let n = ${closures}000;" "$prog"; then
    echo "couldnt set the closure count, bench/closures.gl needs a 'let n = ...;' line"
    exit 1
fi

# time reports max rss in bytes on macos and in kilobytes on linux
if [ "$(uname)" == "Darwin" ]; then
    /usr/bin/time -l "$glyph" "$prog" 2>&1 >/dev/null |
        awk -v k="$closures" '/maximum resident set size/ { printf "peak memory (%sk closures): %.1f MB\n", k, $1 / 1048576 }'
else
    /usr/bin/time -v "$glyph" "$prog" 2>&1 >/dev/null |
        awk -v k="$closures" '/Maximum resident set size/ { printf "peak memory (%sk closures): %.1f MB\n", k, $6 / 1024 }'
fi
