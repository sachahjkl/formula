#!/bin/sh
# Formula Trusting-Trust Bootstrap Seed — Linux/POSIX x86-64 end-to-end runner
#
# Requires ONLY POSIX sh, awk, printf, chmod, cmp, and mkdir (no xxd, no C
# compiler, no assembler, no linker, no Python).
#
# Usage: sh bootstrap/seed/linux/bootstrap.sh [out_dir]

set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SEED_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)
OUT_DIR=${1:-"$SEED_DIR/out_linux"}

mkdir -p "$OUT_DIR"

echo "[Stage 0] Decoding linux/hex0.hex with pure POSIX sh + awk + printf..."
LC_ALL=C awk '
BEGIN {
	for (i = 0; i < 10; i++) h[i ""] = i
	h["a"]=h["A"]=10; h["b"]=h["B"]=11; h["c"]=h["C"]=12
	h["d"]=h["D"]=13; h["e"]=h["E"]=14; h["f"]=h["F"]=15
}
{
	sub(/[#;].*/, "")
	n = length($0)
	for (i = 1; i <= n; i++) {
		c = substr($0, i, 1)
		if (c in h) {
			if (have) { printf "\\%03o", hi * 16 + h[c]; have = 0 }
			else { hi = h[c]; have = 1 }
		}
	}
}' "$SCRIPT_DIR/hex0.hex" | while IFS= read -r line || [ -n "$line" ]; do
	printf "$line"
done > "$OUT_DIR/hex0"
chmod +x "$OUT_DIR/hex0"

echo "[Stage 0] Verifying hex0 self-reproduction from commented linux/hex0.hex0..."
"$OUT_DIR/hex0" "$SCRIPT_DIR/hex0.hex0" "$OUT_DIR/hex0_gen2"
cmp -s "$OUT_DIR/hex0" "$OUT_DIR/hex0_gen2"
echo "  OK: hex0 == hex0(hex0.hex0) ($(wc -c < "$OUT_DIR/hex0") bytes)"

echo "[Stage 1] Building linux/hex2 from hex2.hex0 using hex0..."
"$OUT_DIR/hex0" "$SCRIPT_DIR/hex2.hex0" "$OUT_DIR/hex2"

echo "[Stage 1] Verifying hex2 self-rebuild fixed point..."
"$OUT_DIR/hex2" "$SCRIPT_DIR/hex2.hex0" "$OUT_DIR/hex2_gen2"
cmp -s "$OUT_DIR/hex2" "$OUT_DIR/hex2_gen2"
echo "  OK: hex2 == hex2(hex2.hex0) ($(wc -c < "$OUT_DIR/hex2") bytes)"

echo "[Stage 2] Building linux/m0 macro expander from m0.hex2 using hex2..."
"$OUT_DIR/hex2" "$SCRIPT_DIR/m0.hex2" "$OUT_DIR/m0"
echo "  OK: m0 built ($(wc -c < "$OUT_DIR/m0") bytes)"

echo "[Stage 3] Building linux/fm0 Formula-0 compiler using m0 + hex2..."
"$OUT_DIR/m0" "$SEED_DIR/common/x86_64.def" "$SCRIPT_DIR/fm0.m0" "$OUT_DIR/fm0.hex2"
"$OUT_DIR/hex2" "$OUT_DIR/fm0.hex2" "$OUT_DIR/fm0"
echo "  OK: fm0 built ($(wc -c < "$OUT_DIR/fm0") bytes)"

echo "[Verify] Compiling and running Formula-0 tests with fm0 + hex2..."
"$OUT_DIR/fm0" "$SEED_DIR/tests/hello.fm" "$OUT_DIR/hello.hex2"
"$OUT_DIR/hex2" "$OUT_DIR/hello.hex2" "$OUT_DIR/hello"
"$OUT_DIR/hello"

"$OUT_DIR/fm0" "$SEED_DIR/tests/fib.fm" "$OUT_DIR/fib.hex2"
"$OUT_DIR/hex2" "$OUT_DIR/fib.hex2" "$OUT_DIR/fib"
"$OUT_DIR/fib"

echo "[Verify] Full-circle closed loop: compiling hex0_fm0.fm and rebuilding Stage 0 hex0..."
"$OUT_DIR/fm0" "$SEED_DIR/tests/hex0_fm0.fm" "$OUT_DIR/hex0_fm0.hex2"
"$OUT_DIR/hex2" "$OUT_DIR/hex0_fm0.hex2" "$OUT_DIR/hex0_fm0"
"$OUT_DIR/hex0_fm0" "$SCRIPT_DIR/hex0.hex0" "$OUT_DIR/hex0_from_fm0"
cmp -s "$OUT_DIR/hex0" "$OUT_DIR/hex0_from_fm0"
echo "  OK: fm0(hex0_fm0.fm) reproduces Stage 0 hex0 byte-for-byte!"

echo "All Linux bootstrap seed stages verified in $OUT_DIR."
