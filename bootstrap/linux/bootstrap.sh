#!/bin/sh
# Formula Zero-C Trusting-Trust Bootstrap — Linux x86-64
#
# Requires ONLY POSIX sh, awk, printf, chmod, cmp, and mkdir (no C compiler,
# no assembler, no linker, no Python).
#
# Usage: sh bootstrap/linux/bootstrap.sh [--test] [--quiet] [out_dir]
#   Default out_dir: build/bootstrap

set -eu

RUN_TESTS=0
QUIET=0
OUT_ARG=""
for arg in "$@"; do
	case "$arg" in
		--test)  RUN_TESTS=1 ;;
		--quiet) QUIET=1 ;;
		-h|--help)
			echo "Usage: sh bootstrap/linux/bootstrap.sh [--test] [--quiet] [out_dir]"
			echo "Builds the zero-C bootstrap chain into <out_dir>/seed and <out_dir>/stages/bootstrap."
			echo "Default out_dir: build/bootstrap"
			exit 0
			;;
		*)
			OUT_ARG="$arg"
			;;
	esac
done

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BOOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)
REPO_ROOT=$(CDPATH= cd -- "$BOOT_DIR/.." && pwd)
if [ -n "$OUT_ARG" ]; then
	OUT_DIR="$OUT_ARG"
else
	OUT_DIR="$REPO_ROOT/build/bootstrap"
fi

mkdir -p "$OUT_DIR/seed" "$OUT_DIR/stages"
OUT_DIR=$(CDPATH= cd -- "$OUT_DIR" && pwd)
SEED_OUT="$OUT_DIR/seed"
STAGES_OUT="$OUT_DIR/stages"

say() {
	if [ "$QUIET" -eq 0 ]; then
		echo "$1"
	fi
}

size_of() {
	wc -c < "$1" | tr -d ' '
}

# hex0 (decoded from plain-text hex with POSIX awk + printf, then self-checked)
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
done > "$SEED_OUT/hex0"
chmod +x "$SEED_OUT/hex0"
"$SEED_OUT/hex0" "$SCRIPT_DIR/hex0.hex0" "$SEED_OUT/hex0_check"
cmp -s "$SEED_OUT/hex0" "$SEED_OUT/hex0_check"
rm -f "$SEED_OUT/hex0_check"
say "bootstrap: hex0 ($(size_of "$SEED_OUT/hex0") B, fixed point ok)"

# hex2 (two-pass hex assembler with labels/relocations, self-checked)
"$SEED_OUT/hex0" "$SCRIPT_DIR/hex2.hex0" "$SEED_OUT/hex2"
"$SEED_OUT/hex2" "$SCRIPT_DIR/hex2.hex0" "$SEED_OUT/hex2_check"
cmp -s "$SEED_OUT/hex2" "$SEED_OUT/hex2_check"
rm -f "$SEED_OUT/hex2_check"
say "bootstrap: hex2 ($(size_of "$SEED_OUT/hex2") B, fixed point ok)"

# m0 (symbolic macro expander)
"$SEED_OUT/hex2" "$SCRIPT_DIR/m0.hex2" "$SEED_OUT/m0"
say "bootstrap: m0 ($(size_of "$SEED_OUT/m0") B)"

# proto (single-file minimal compiler written in m0 macros, emits .hex2)
"$SEED_OUT/m0" "$BOOT_DIR/common/x86_64.def" "$SCRIPT_DIR/proto.m0" "$SEED_OUT/proto.hex2"
"$SEED_OUT/hex2" "$SEED_OUT/proto.hex2" "$SEED_OUT/proto"
say "bootstrap: proto ($(size_of "$SEED_OUT/proto") B)"

# bridge (multi-file subset compiler written in proto, emits .hex2)
cat "$BOOT_DIR/bridge/os_linux.fm" "$BOOT_DIR/bridge/core.fm" > "$SEED_OUT/bridge_linux.fm"
"$SEED_OUT/proto" "$SEED_OUT/bridge_linux.fm" "$SEED_OUT/bridge.hex2"
"$SEED_OUT/hex2" "$SEED_OUT/bridge.hex2" "$SEED_OUT/bridge"
say "bootstrap: bridge ($(size_of "$SEED_OUT/bridge") B)"

# seed (native Formula seed compiler, emits ELF64/PE32+ directly)
"$SEED_OUT/bridge" -o "$SEED_OUT/seed.hex2" \
	"$BOOT_DIR/seed/os_linux.fm" \
	"$BOOT_DIR/seed/ast.fm" \
	"$BOOT_DIR/seed/wide.fm" \
	"$BOOT_DIR/seed/lexer.fm" \
	"$BOOT_DIR/seed/parser.fm" \
	"$BOOT_DIR/seed/loader.fm" \
	"$BOOT_DIR/seed/checker.fm" \
	"$BOOT_DIR/seed/checker_body.fm" \
	"$BOOT_DIR/seed/x64.fm" \
	"$BOOT_DIR/seed/codegen.fm" \
	"$BOOT_DIR/seed/codegen_wide.fm" \
	"$BOOT_DIR/seed/codegen_expr.fm" \
	"$BOOT_DIR/seed/output.fm" \
	"$BOOT_DIR/seed/main.fm"
"$SEED_OUT/hex2" "$SEED_OUT/seed.hex2" "$SEED_OUT/seed"
say "bootstrap: seed ($(size_of "$SEED_OUT/seed") B)"

# bootstrap compiler (src/bootstrap -> stages/bootstrap)
(cd "$REPO_ROOT" && "$SEED_OUT/seed" build src/bootstrap -o "$STAGES_OUT/bootstrap")
say "bootstrap: stages/bootstrap ($(size_of "$STAGES_OUT/bootstrap") B)"

# Optional seed verification battery (positive + negative tests, silent unless one fails)
if [ "$RUN_TESTS" -eq 1 ]; then
	VERIFY_OUT="$OUT_DIR/verify"
	mkdir -p "$VERIFY_OUT"
	proto_count=0

	# Positive proto tests (hello, fib, and closed-loop hex0 reproduction)
	for name in hello fib; do
		"$SEED_OUT/proto" "$BOOT_DIR/tests/$name.fm" "$VERIFY_OUT/$name.hex2"
		"$SEED_OUT/hex2" "$VERIFY_OUT/$name.hex2" "$VERIFY_OUT/$name"
		"$VERIFY_OUT/$name" > "$VERIFY_OUT/$name.out" 2>&1 || {
			echo "bootstrap: FAIL: proto test $name failed:" >&2
			cat "$VERIFY_OUT/$name.out" >&2
			exit 1
		}
		proto_count=$((proto_count + 1))
	done

	"$SEED_OUT/proto" "$BOOT_DIR/tests/hex0_proto.fm" "$VERIFY_OUT/hex0_proto.hex2"
	"$SEED_OUT/hex2" "$VERIFY_OUT/hex0_proto.hex2" "$VERIFY_OUT/hex0_proto"
	"$VERIFY_OUT/hex0_proto" "$SCRIPT_DIR/hex0.hex0" "$VERIFY_OUT/hex0_from_proto"
	cmp -s "$SEED_OUT/hex0" "$VERIFY_OUT/hex0_from_proto" || {
		echo "bootstrap: FAIL: proto(hex0_proto.fm) did not reproduce hex0 byte-for-byte" >&2
		exit 1
	}
	proto_count=$((proto_count + 1))
	say "bootstrap: proto tests ok ($proto_count)"

	pos_count=0
	neg_count=0
	cr=$(printf '\r')

	programs="$BOOT_DIR/tests/seed_programs.txt"
	while IFS= read -r line || [ -n "$line" ]; do
		line=${line%"$cr"}
		name=${line%% *}
		case "$name" in
			*[!a-z0-9_]*) name= ;;
			seed_?*) ;;
			*) name= ;;
		esac
		if [ -z "$name" ]; then echo "bootstrap: FAIL: invalid entry in $programs: $line" >&2; exit 1; fi
		case "$line" in
			"$name") target=linux; bin="$VERIFY_OUT/$name" ;;
			"$name windows") target=windows; bin="$VERIFY_OUT/$name.exe" ;;
			*) echo "bootstrap: FAIL: invalid entry in $programs: $line" >&2; exit 1 ;;
		esac
		"$SEED_OUT/seed" --target "$target" build "$BOOT_DIR/tests/$name" -o "$bin" </dev/null > "$VERIFY_OUT/$name.log" 2>&1 || {
			echo "bootstrap: FAIL: seed failed to build $name:" >&2
			cat "$VERIFY_OUT/$name.log" >&2
			exit 1
		}
		if [ "$target" = linux ]; then
			"$bin" </dev/null > "$VERIFY_OUT/$name.out" 2>&1 || {
				status=$?
				echo "bootstrap: FAIL: $name exited with status $status:" >&2
				cat "$VERIFY_OUT/$name.out" >&2
				exit 1
			}
		fi
		pos_count=$((pos_count + 1))
	done < "$programs"
	if [ "$pos_count" -eq 0 ]; then echo "bootstrap: FAIL: $programs is empty" >&2; exit 1; fi

	refusals="$BOOT_DIR/tests/seed_refusals.txt"
	while IFS= read -r line || [ -n "$line" ]; do
		line=${line%"$cr"}
		source_name=${line%% *}
		expected=${line#* }
		case "$source_name" in
			seed_constants_refused/*) name=refused_${source_name#*/} ;;
			seed_*) name=${source_name%.txt} ;;
			*) name= ;;
		esac
		case "$name" in
			""|seed_|refused_|*[!a-z0-9_]*) echo "bootstrap: FAIL: invalid refusal: $source_name" >&2; exit 1 ;;
		esac
		if [ "$line" = "$source_name" ] || [ -z "$expected" ]; then
			echo "bootstrap: FAIL: missing expected diagnostic for $name in $refusals" >&2
			exit 1
		fi
		source_path="$BOOT_DIR/tests/$source_name"
		case "$source_name" in
			*.txt) cat "$source_path" > "$VERIFY_OUT/$name.fm"; source_path="$VERIFY_OUT/$name.fm" ;;
		esac
		target=linux
		if [ "$name" = seed_foreign_library ]; then target=windows; fi
		status=0
		"$SEED_OUT/seed" --target "$target" build "$source_path" -o "$VERIFY_OUT/$name" > "$VERIFY_OUT/$name.log" 2>&1 || status=$?
		if [ "$status" -ne 1 ]; then
			echo "bootstrap: FAIL: $name: expected exit status 1, got $status" >&2
			cat "$VERIFY_OUT/$name.log" >&2
			exit 1
		fi
		case "$(cat "$VERIFY_OUT/$name.log")" in
			*"error: $expected"*) ;;
			*) echo "bootstrap: FAIL: $name: expected $expected" >&2; cat "$VERIFY_OUT/$name.log" >&2; exit 1 ;;
		esac
		neg_count=$((neg_count + 1))
	done < "$refusals"
	if [ "$neg_count" -eq 0 ]; then echo "bootstrap: FAIL: $refusals is empty" >&2; exit 1; fi

	say "bootstrap: seed tests ok ($pos_count positive, $neg_count negative)"
fi

if [ "$QUIET" -eq 0 ]; then
	REL_BOOT="$STAGES_OUT/bootstrap"
	case "$REL_BOOT" in
		"$REPO_ROOT"/*) REL_BOOT="./${REL_BOOT#"$REPO_ROOT"/}" ;;
	esac
	echo ""
	echo "Built $REL_BOOT"
	echo ""
	echo "Next steps:"
	echo "  $REL_BOOT --threads 1 build src/driver -o build/formula-debug"
	echo "  ./build/formula-debug build src/driver -o build/formula --release"
	echo "  ./build/formula build tools/formulatool/build.fm --release --out build"
fi
