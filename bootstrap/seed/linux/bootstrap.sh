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
REPO_ROOT=$(CDPATH= cd -- "$SEED_DIR/../.." && pwd)
OUT_DIR=${1:-"$SEED_DIR/out_linux"}

mkdir -p "$OUT_DIR"
OUT_DIR=$(CDPATH= cd -- "$OUT_DIR" && pwd)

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

echo "[Stage 4] Building linux/fm1 Formula-1 compiler using fm0 + hex2..."
cat "$SEED_DIR/fm1/fm1_os_linux.fm" "$SEED_DIR/fm1/fm1_core.fm" > "$OUT_DIR/fm1_linux.fm"
"$OUT_DIR/fm0" "$OUT_DIR/fm1_linux.fm" "$OUT_DIR/fm1.hex2"
"$OUT_DIR/hex2" "$OUT_DIR/fm1.hex2" "$OUT_DIR/fm1"
echo "  OK: fm1 built ($(wc -c < "$OUT_DIR/fm1") bytes)"

echo "[Stage 5] Building linux/fm2 Formula-2 compiler using fm1 + hex2..."
"$OUT_DIR/fm1" -o "$OUT_DIR/fm2.hex2" \
	"$SEED_DIR/fm2/os_linux.fm" \
	"$SEED_DIR/fm2/ast.fm" \
	"$SEED_DIR/fm2/lexer.fm" \
	"$SEED_DIR/fm2/parser.fm" \
	"$SEED_DIR/fm2/loader.fm" \
	"$SEED_DIR/fm2/checker.fm" \
	"$SEED_DIR/fm2/checker_body.fm" \
	"$SEED_DIR/fm2/x64.fm" \
	"$SEED_DIR/fm2/codegen.fm" \
	"$SEED_DIR/fm2/codegen_expr.fm" \
	"$SEED_DIR/fm2/output.fm" \
	"$SEED_DIR/fm2/main.fm"
"$OUT_DIR/hex2" "$OUT_DIR/fm2.hex2" "$OUT_DIR/fm2"
echo "  OK: fm2 built ($(wc -c < "$OUT_DIR/fm2") bytes)"

echo "[Verify] fm2 reads #load and constant aggregates, and refuses a constant that it cannot evaluate, an order of strings and a procedure of another DLL..."
"$OUT_DIR/fm2" build "$SEED_DIR/tests/fm2_load" -o "$OUT_DIR/fm2_load"
"$OUT_DIR/fm2_load"
"$OUT_DIR/fm2" build "$SEED_DIR/tests/fm2_constants" -o "$OUT_DIR/fm2_constants"
"$OUT_DIR/fm2_constants" || {
	status=$?
	echo "  FAIL: fm2_constants stopped with exit code $status: fm2 misreads a constant aggregate" >&2
	exit 1
}
echo "  (fm2 must refuse each program of fm2_constants_refused; their errors follow)"
for case_dir in "$SEED_DIR"/tests/fm2_constants_refused/*/; do
	case_name=$(basename "$case_dir")
	if "$OUT_DIR/fm2" build "$case_dir" -o "$OUT_DIR/fm2_refused_$case_name"; then
		echo "  FAIL: fm2 built fm2_constants_refused/$case_name, an element of a constant aggregate that it does not write" >&2
		exit 1
	fi
done
echo "  (fm2 must refuse the next three programs; their errors follow)"
if "$OUT_DIR/fm2" build "$SEED_DIR/tests/fm2_refuses" -o "$OUT_DIR/fm2_refuses"; then
	echo "  FAIL: fm2 built a program with a constant that it cannot evaluate" >&2
	exit 1
fi
if "$OUT_DIR/fm2" build "$SEED_DIR/tests/fm2_string_order" -o "$OUT_DIR/fm2_string_order"; then
	echo "  FAIL: fm2 built a program that orders strings" >&2
	exit 1
fi
if "$OUT_DIR/fm2" --target windows build "$SEED_DIR/tests/fm2_foreign_library" -o "$OUT_DIR/fm2_foreign_library.exe"; then
	echo "  FAIL: fm2 imported from kernel32.dll a procedure of another library" >&2
	exit 1
fi
echo "  OK: fm2 reads #load and constant aggregates, and refuses what it cannot evaluate, write or import"

echo "[Stage 6] Building Stage 1 compiler (src/stage1 -> stage1) using fm2..."
(cd "$REPO_ROOT" && "$OUT_DIR/fm2" build src/stage1 -o "$OUT_DIR/stage1")
echo "  OK: stage1 built ($(wc -c < "$OUT_DIR/stage1") bytes)"

echo "All Linux zero-C bootstrap stages verified in $OUT_DIR."
