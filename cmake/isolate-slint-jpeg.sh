#!/usr/bin/env bash
# Skia embeds a private libjpeg in Slint's Rust static library. Its ABI may
# differ from JPEG::JPEG, which AWJ and libultrahdr are compiled against.
set -euo pipefail
export LC_ALL=C
nm=$1
objcopy=$2
slint=$3
jpeg=$4
out=$5
work=$(mktemp -d "$out.tmp.XXXXXX")
trap 'rm -f "$work"/{slint,jpeg,symbols,private.a}; rmdir "$work"' EXIT

# Include the internal 12/16-bit entry points as well as the public API.
# Work on a separate archive, leaving Cargo's output and the SDK untouched.
"$nm" -g --defined-only -j "$slint" | sort -u > "$work/slint"
"$nm" -g --defined-only -j "$jpeg" | sort -u > "$work/jpeg"
comm -12 "$work/slint" "$work/jpeg" | awk '/^j/ {print $1, "awj_skia_" $1}' > "$work/symbols"
if [[ -s "$work/symbols" ]]; then
    "$objcopy" --redefine-syms="$work/symbols" "$slint" "$work/private.a"
else
    cp "$slint" "$work/private.a"
fi
mv "$work/private.a" "$out"
