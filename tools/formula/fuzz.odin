package formula_tool

import "core:fmt"
import "core:os"
import "core:strconv"
import "core:strings"
import "core:time"

FUZZ_FOLDER :: "build/fuzz"
FUZZ_COUNT_DEFAULT :: 100
FUZZ_SEED_DEFAULT :: u64(1)
FUZZ_TIMEOUT_SECONDS :: 15

Fuzz_Options :: struct {
	count:    int,
	seed:     u64,
	sanitize: bool,
}

// SplitMix64 generator: every case derives its own stream from its seed, so
// --seed S --count 1 reproduces any failure identically.
Fuzz_Rng :: struct {
	state: u64,
}

fuzz_rng_make :: proc(seed: u64) -> Fuzz_Rng {
	return Fuzz_Rng{state = seed ~ 0x9E3779B97F4A7C15}
}

fuzz_rng_next :: proc(r: ^Fuzz_Rng) -> u64 {
	r.state += 0x9E3779B97F4A7C15
	z := r.state
	z = (z ~ (z >> 30)) * 0xBF58476D1CE4E5B9
	z = (z ~ (z >> 27)) * 0x94D049BB133111EB
	return z ~ (z >> 31)
}

fuzz_rng_int :: proc(r: ^Fuzz_Rng, limit: int) -> int {
	if limit <= 1 {
		return 0
	}
	return int(fuzz_rng_next(r) % u64(limit))
}

fuzz_rng_range :: proc(r: ^Fuzz_Rng, lo, hi: int) -> int {
	if hi <= lo {
		return lo
	}
	return lo + fuzz_rng_int(r, hi - lo + 1)
}

fuzz_rng_bool :: proc(r: ^Fuzz_Rng, num, den: int) -> bool {
	return fuzz_rng_int(r, den) < num
}

fuzz_rng_pick :: proc(r: ^Fuzz_Rng, items: []$T) -> T {
	return items[fuzz_rng_int(r, len(items))]
}

fuzz_main :: proc(arguments: []string) -> bool {
	options := Fuzz_Options{
		count = FUZZ_COUNT_DEFAULT,
		seed  = FUZZ_SEED_DEFAULT,
	}
	valid := true
	for index := 0; index < len(arguments); index += 1 {
		arg := arguments[index]
		switch {
		case arg == "--count" && index + 1 < len(arguments):
			index += 1
			n, ok := strconv.parse_int(arguments[index])
			valid = valid && ok && n > 0
			options.count = n
		case arg == "--seed" && index + 1 < len(arguments):
			index += 1
			s, ok := strconv.parse_u64(arguments[index])
			valid = valid && ok
			options.seed = s
		case arg == "--sanitize":
			options.sanitize = true
		case:
			valid = false
		}
	}
	if !valid {
		fmt.eprintln(USAGE)
		os.exit(2)
	}
	return fuzz(options)
}

// Runs a command under a hard timeout on Linux so hangs fail deterministically.
fuzz_command_to_file :: proc(command: []string, output_path: string, timeout_seconds := FUZZ_TIMEOUT_SECONDS) -> (state: os.Process_State, output: []byte, timed_out: bool, ok: bool) {
	full := command
	when ODIN_OS != .Windows {
		prefix := [4]string{"timeout", "-k", "2", fmt.tprintf("%d", timeout_seconds)}
		wrapped := make([]string, len(prefix) + len(command), context.temp_allocator)
		copy(wrapped, prefix[:])
		copy(wrapped[len(prefix):], command)
		full = wrapped
	}
	state, output, ok = command_to_file(full, output_path)
	if ok && (state.exit_code == 124 || state.exit_code == 137) {
		timed_out = true
	}
	return
}

fuzz_has_sanitizer_error :: proc(text: string) -> bool {
	return strings.contains(text, "AddressSanitizer") ||
		strings.contains(text, "LeakSanitizer") ||
		strings.contains(text, "UndefinedBehaviorSanitizer") ||
		strings.contains(text, "runtime error:") ||
		strings.contains(text, "fault of the compiler")
}

// ---------------------------------------------------------------------------
// Part A: Crash fuzzer (lexer / parser / checker / lowering / optimizer)
// ---------------------------------------------------------------------------

FUZZ_KEYWORDS := [?]string{
	"module", "import", "proc", "struct", "enum", "union", "distinct", "bit_set",
	"if", "else", "for", "in", "switch", "case", "fallthrough", "defer",
	"return", "break", "continue", "when", "using", "is", "not_in",
	"or_return", "or_else", "or_break", "or_continue", "transmute", "cast",
	"auto_cast", "size_of", "align_of", "len", "cap", "typeid", "where",
	"context", "push_context", "select", "reduce", "bits", "min", "max",
	"read", "write", "copy", "raw_data", "Atomic", "volatile",
}

FUZZ_DIRECTIVES := [?]string{
	"#run", "#insert", "#code", "#assert", "#simd", "#reduce", "#no_vectorize",
	"#no_bounds_check", "#force_inline", "#force_no_inline", "#packed",
	"#align", "#raw_union", "#partial", "#reverse", "#secure", "#config",
	"#load", "#collection", "#no_nil", "#shared_nil", "#unroll",
}

FUZZ_OPERATORS := [?]string{
	"+", "-", "*", "/", "%", "&", "|", "~", "<<", ">>", "&~",
	"+|", "-|", "*|", "+?", "-?", "*?",
	"==", "!=", "<", "<=", ">", ">=", "&&", "||", "!", "?", ":",
	":=", "::", "=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "~=",
	"..", "..<", "..=", "->", "^", "[^]", "[]", ".", ",", ";", "(", ")", "{", "}", "[", "]",
}

FUZZ_TYPES := [?]string{
	"int", "uint", "i8", "u8", "i16", "u16", "i32", "u32", "i64", "u64",
	"i128", "u128", "f32", "f64", "bool", "string", "cstring", "rawptr",
	"uintptr", "u16be", "u32be", "u64be", "u32le", "i64le", "any",
	"#simd[4]i32", "#simd[16]u8", "#simd[2]f64", "#simd[0]i32", "#simd[3]u8",
	"^volatile u32", "[^]volatile u64", "Atomic(u64)", "bit_set[0..<64]",
}

fuzz_crash_malformed_lex :: proc(r: ^Fuzz_Rng) -> []byte {
	b := strings.builder_make()
	strings.write_string(&b, "module fuzz_lex\n")
	count := fuzz_rng_range(r, 8, 40)
	for _ in 0 ..< count {
		kind := fuzz_rng_int(r, 12)
		switch kind {
		case 0:
			// Invalid UTF-8 sequences and lone continuation / overlong bytes.
			bad := [?][]byte{
				{0xFF, 0xFE, 0x80, 0xC0, 0xAF},
				{0xE0, 0x80, 0x80},
				{0xF4, 0x90, 0x80, 0x80},
				{0xC2},
				{0xED, 0xA0, 0x80},
			}
			strings.write_bytes(&b, fuzz_rng_pick(r, bad[:]))
		case 1:
			// Embedded NUL bytes inside identifiers, strings, or comments.
			strings.write_string(&b, "x")
			strings.write_byte(&b, 0)
			strings.write_string(&b, "y := \"a")
			strings.write_byte(&b, 0)
			strings.write_string(&b, "b\"\n")
		case 2:
			// Oversized integer / hex / float literals.
			strings.write_string(&b, "A :: ")
			sub := fuzz_rng_int(r, 5)
			switch sub {
			case 0:
				for _ in 0 ..< fuzz_rng_range(r, 40, 200) do strings.write_byte(&b, '9')
			case 1:
				strings.write_string(&b, "0x")
				for _ in 0 ..< fuzz_rng_range(r, 0, 80) do strings.write_byte(&b, 'F')
			case 2:
				strings.write_string(&b, "0b")
				for _ in 0 ..< fuzz_rng_range(r, 0, 140) do strings.write_byte(&b, '1')
			case 3:
				strings.write_string(&b, "1e99999999999999999999999")
			case 4:
				strings.write_string(&b, "0o7777777777777777777777777777777777777777777")
			}
			strings.write_byte(&b, '\n')
		case 3:
			// Unterminated or broken escapes in strings and runes.
			broken := [?]string{
				"\"\\x\" \"\\u\" \"\\U123\" \"\\999\" \"\\\n",
				"'\\x' '' 'abc' '\\u{FFFFFF}' '\n",
				"`unterminated raw string\n",
			}
			strings.write_string(&b, fuzz_rng_pick(r, broken[:]))
		case 4:
			// Nested / unterminated block comments.
			depth := fuzz_rng_range(r, 1, 16)
			for _ in 0 ..< depth do strings.write_string(&b, "/* ")
			strings.write_string(&b, "comment ")
			closes := fuzz_rng_range(r, 0, depth)
			for _ in 0 ..< closes do strings.write_string(&b, "*/ ")
			strings.write_byte(&b, '\n')
		case 5:
			// Very long identifier.
			for _ in 0 ..< fuzz_rng_range(r, 64, 512) do strings.write_byte(&b, 'a')
			strings.write_string(&b, " :: 1\n")
		case 6:
			strings.write_string(&b, fuzz_rng_pick(r, FUZZ_DIRECTIVES[:]))
			strings.write_byte(&b, ' ')
		case 7:
			strings.write_string(&b, fuzz_rng_pick(r, FUZZ_KEYWORDS[:]))
			strings.write_byte(&b, ' ')
		case 8:
			strings.write_string(&b, fuzz_rng_pick(r, FUZZ_OPERATORS[:]))
		case 9:
			// Mixed CR/LF and control characters.
			strings.write_bytes(&b, {0x0D, 0x0A, 0x0B, 0x0C, 0x1B, 0x7F})
		case 10:
			// Degenerate punctuation soup.
			for _ in 0 ..< fuzz_rng_range(r, 4, 24) {
				strings.write_byte(&b, u8(fuzz_rng_range(r, 33, 126)))
			}
			strings.write_byte(&b, '\n')
		case:
			strings.write_string(&b, "p :: proc() { x := 1 + 2 }\n")
		}
	}
	return transmute([]byte)strings.to_string(b)
}

fuzz_crash_deep_nesting :: proc(r: ^Fuzz_Rng) -> []byte {
	b := strings.builder_make()
	strings.write_string(&b, "module fuzz_nest\n")
	variant := fuzz_rng_int(r, 6)
	depth := fuzz_rng_range(r, 80, 320)
	switch variant {
	case 0:
		// Deeply nested parenthesized expressions.
		strings.write_string(&b, "main :: proc() -> int {\n\treturn ")
		for _ in 0 ..< depth do strings.write_string(&b, "(")
		strings.write_string(&b, "1")
		for _ in 0 ..< depth do strings.write_string(&b, " + 1)")
		strings.write_string(&b, "\n}\n")
	case 1:
		// Deeply nested pointer / slice / array types.
		strings.write_string(&b, "T :: ")
		for _ in 0 ..< depth {
			k := fuzz_rng_int(r, 3)
			if k == 0 do strings.write_string(&b, "^")
			else if k == 1 do strings.write_string(&b, "[]")
			else do strings.write_string(&b, "[1]")
		}
		strings.write_string(&b, "int\nmain :: proc() -> int { x: T; _ = x; return 0 }\n")
	case 2:
		// Deeply nested blocks and if/else chains.
		strings.write_string(&b, "main :: proc(x: int) -> int {\n\tr := x\n")
		for i in 0 ..< depth {
			fmt.sbprintf(&b, "if r > %d {{ r += 1; ", i)
		}
		for _ in 0 ..< depth do strings.write_string(&b, "}")
		strings.write_string(&b, "\n\treturn r\n}\n")
	case 3:
		// Deeply nested calls.
		strings.write_string(&b, "f :: proc(x: int) -> int { return x + 1 }\nmain :: proc() -> int {\n\treturn ")
		for _ in 0 ..< depth do strings.write_string(&b, "f(")
		strings.write_string(&b, "0")
		for _ in 0 ..< depth do strings.write_string(&b, ")")
		strings.write_string(&b, "\n}\n")
	case 4:
		// Deeply nested struct literals.
		strings.write_string(&b, "S :: struct { a: int }\nmain :: proc() -> int {\n\tx := ")
		for _ in 0 ..< depth do strings.write_string(&b, "{")
		strings.write_string(&b, "1")
		for _ in 0 ..< depth do strings.write_string(&b, "}")
		strings.write_string(&b, "\n\treturn 0\n}\n")
	case:
		// Deeply nested ternary & binary operators.
		strings.write_string(&b, "main :: proc(a: int) -> int {\n\treturn ")
		for _ in 0 ..< depth do strings.write_string(&b, "a > 0 ? ")
		strings.write_string(&b, "1")
		for _ in 0 ..< depth do strings.write_string(&b, " : 2")
		strings.write_string(&b, "\n}\n")
	}
	return transmute([]byte)strings.to_string(b)
}

fuzz_crash_metaprogramming :: proc(r: ^Fuzz_Rng) -> []byte {
	cases := [?]string{
		"module t\nA :: #run A\n",
		"module t\nloop :: proc() -> int { x := 0; for { x += 1 }; return x }\nX :: #run loop()\n",
		"module t\ndiv0 :: proc() -> int { a := 1; b := 0; return a / b }\nX :: #run div0()\n",
		"module t\nrec :: proc(n: int) -> int { return rec(n + 1) + 1 }\nX :: #run rec(0)\n",
		"module t\n#insert 123\n",
		"module t\n#insert \"module bad :: proc(\"\n",
		"module t\n#insert \"#insert \\\"#insert \\\\\\\"x := \\\\\\\"\\\"\"\n",
		"module t\nf :: proc() -> int { #insert \"return 1 + \" }\n",
		"module t\nX :: #run f()\nf :: proc() -> [X]int { return {} }\n",
		"module t\nS :: struct { x: [#run bad()]int }\nbad :: proc() -> int { return -5 }\n",
		"module t\n#run #run #run 1\n",
		"module t\nmain :: proc() -> int { x := #code { a := 1; return a }; return int(x) }\n",
		"module t\nmain :: proc() -> int { #insert \"\"; return #run main() }\n",
		"module t\nptr_bad :: proc() -> int { p: ^int = nil; return p^ }\nX :: #run ptr_bad()\n",
		"module t\noob :: proc() -> int { a: [4]int; i := 99; return a[i] }\nX :: #run oob()\n",
	}
	b := strings.builder_make()
	strings.write_string(&b, fuzz_rng_pick(r, cases[:]))
	if fuzz_rng_bool(r, 1, 2) {
		fmt.sbprintf(&b, "\nEXTRA :: #run (%d / %d)\n", fuzz_rng_range(r, -5, 5), fuzz_rng_range(r, 0, 2))
	}
	return transmute([]byte)strings.to_string(b)
}

fuzz_crash_simd :: proc(r: ^Fuzz_Rng) -> []byte {
	cases := [?]string{
		"module t\nV :: #simd[0]i32\nmain :: proc() -> int { v: V; _ = v; return 0 }\n",
		"module t\nV :: #simd[-4]i32\nmain :: proc() -> int { v: V; _ = v; return 0 }\n",
		"module t\nV :: #simd[3]i32\nmain :: proc() -> int { v: V; _ = v; return 0 }\n",
		"module t\nV :: #simd[1024]i32\nmain :: proc() -> int { v: V; _ = v; return 0 }\n",
		"module t\nV :: #simd[4]string\nmain :: proc() -> int { v: V; _ = v; return 0 }\n",
		"module t\nS :: struct { a: int }\nV :: #simd[4]S\nmain :: proc() -> int { v: V; _ = v; return 0 }\n",
		"module t\nmain :: proc() -> int {\n\ta := #simd[4]i32{1,2,3,4}\n\tb := #simd[8]i16{1,2,3,4,5,6,7,8}\n\tc := select(a < a, a, b)\n\treturn int(c[0])\n}\n",
		"module t\nmain :: proc() -> int {\n\ta := #simd[4]i32{1,2,3,4}\n\treturn int(bits(a).first) + int(reduce(/, a))\n}\n",
		"module t\nopaque :: proc(x: i32) -> i32 { return x + 1 }\nmain :: proc() -> int {\n\ta: [16]i32\n\tfor #simd i in 0..<16 { a[i] = opaque(i32(i)) }\n\treturn int(a[0])\n}\n",
		"module t\nmain :: proc() -> int {\n\ta: [16]i32\n\tfor #simd i in 1..<16 { a[i] = a[i - 1] + 1 }\n\treturn int(a[15])\n}\n",
		"module t\nmain :: proc() -> int {\n\ttotal: i32 = 0\n\tfor #simd i in 0..<16 {\n\t\t#reduce(/) total\n\t\ttotal += i32(i)\n\t}\n\treturn int(total)\n}\n",
		"module t\nmain :: proc() -> int {\n\ta := #simd[4]f32{1,2,3,4}\n\tb := a +| a\n\treturn int(min(b) + max(b))\n}\n",
	}
	return transmute([]byte)strings.clone(fuzz_rng_pick(r, cases[:]))
}

fuzz_crash_switch :: proc(r: ^Fuzz_Rng) -> []byte {
	cases := [?]string{
		"module t\nS :: struct { a, b: int }\nmain :: proc(s: S) -> int {\n\tswitch s {\n\tcase S{a = 1, b = 2}: return 1\n\tcase S{a = 1} if s.b > 0: return 2\n\tcase: return 0\n\t}\n}\n",
		"module t\nmain :: proc(x: int) -> int {\n\tswitch x {\n\tcase 0..=10: fallthrough\n\tcase 5..=15: fallthrough\n\tcase: fallthrough\n\t}\n\treturn x\n}\n",
		"module t\nU :: union { int, f64, string }\nmain :: proc(u: U) -> int {\n\tswitch &v in u {\n\tcase int: v += 1; return v\n\tcase f64: return int(v)\n\tcase string: return len(v)\n\tcase bool: return 0\n\t}\n\treturn 0\n}\n",
		"module t\nmain :: proc(x: int) -> int {\n\tswitch x {\n\tcase int(0..<10) if x is int(2..=8): return 1\n\tcase _: return 2\n\t}\n}\n",
		"module t\nmain :: proc() -> int {\n\tswitch {\n\tcase 123: return 1\n\tcase \"abc\": return 2\n\t}\n\treturn 0\n}\n",
		"module t\nE :: enum u8 { A, B, C }\nmain :: proc(e: E) -> int {\n\t#partial switch e {\n\tcase .A, .A: return 1\n\tcase .Z: return 2\n\t}\n\treturn 0\n}\n",
	}
	return transmute([]byte)strings.clone(fuzz_rng_pick(r, cases[:]))
}

fuzz_crash_generics :: proc(r: ^Fuzz_Rng) -> []byte {
	cases := [?]string{
		"module t\nBox :: struct($T: typeid) { next: Box(^T) }\nmain :: proc() -> int { b: Box(int); _ = b; return 0 }\n",
		"module t\nf :: proc(x: $T) -> $U where T == U { return x }\nmain :: proc() -> int { return f(1) }\n",
		"module t\nf :: proc(x: [$N]$T) -> int where N > 0 { return N }\nmain :: proc() -> int { return f(123) }\n",
		"module t\nS :: struct($T: typeid, $N: int) { data: [N]T }\nmain :: proc() -> int { x: S(int, -1); _ = x; return 0 }\n",
		"module t\nrec :: proc(x: $T) -> int { return rec(^T{}) }\nmain :: proc() -> int { return rec(1) }\n",
		"module t\nE :: enum u8 { A, B }\nf :: proc(s: bit_set[$E; u64]) -> int { return card(s) }\nmain :: proc() -> int { x: bit_set[E; u8]; return f(x) }\n",
		"module t\nf :: proc($T: typeid) -> T { return {} }\nmain :: proc() -> int { return f(f) }\n",
	}
	return transmute([]byte)strings.clone(fuzz_rng_pick(r, cases[:]))
}

fuzz_crash_constructs :: proc(r: ^Fuzz_Rng) -> []byte {
	cases := [?]string{
		"module t\nS :: struct { a: S }\nmain :: proc() -> int { s: S; _ = s; return 0 }\n",
		"module t\nmain :: proc() -> int { x: u32 = 1; y := transmute(u64)x; return int(y) }\n",
		"module t\nmain :: proc() -> int { x: Atomic(string); _ = x; return 0 }\n",
		"module t\nmain :: proc() -> int { p: ^volatile int; x := p; return x^ }\n",
		"module t\nmain :: proc() -> int { a, ok := 1 +? 2; _ = ok; b := a +? 3 or_return; return b }\n",
		"module t\nmain :: proc() -> int { #secure x := 123; return x }\n",
		"module t\nmain :: proc() -> int { b: [2]u8; v := read(b[:], u64be); write(b[:], v); return int(v) }\n",
		"module t\nS :: struct #packed #align(0) { a: u8, b: u64 }\nmain :: proc() -> int { s := S{a = 1, c = 2}; return int(s.a) }\n",
		"module t\nmain :: proc() -> int { defer return 1; defer break; return 0 }\n",
		"module t\nmain :: proc() -> int { x: bit_set[0..<500]; return card(x) }\n",
	}
	return transmute([]byte)strings.clone(fuzz_rng_pick(r, cases[:]))
}

fuzz_crash_mutate_bytes :: proc(r: ^Fuzz_Rng, corpus: [][]byte) -> []byte {
	if len(corpus) == 0 {
		return fuzz_crash_malformed_lex(r)
	}
	src := fuzz_rng_pick(r, corpus)
	out := make([dynamic]byte, len(src))
	copy(out[:], src)
	mutations := fuzz_rng_range(r, 1, 16)
	for _ in 0 ..< mutations {
		if len(out) == 0 {
			append(&out, u8(fuzz_rng_range(r, 0, 255)))
			continue
		}
		op := fuzz_rng_int(r, 6)
		pos := fuzz_rng_int(r, len(out))
		switch op {
		case 0:
			// Flip random bit or overwrite byte.
			out[pos] = u8(fuzz_rng_range(r, 0, 255))
		case 1:
			// Insert NUL or invalid UTF-8 byte.
			bad := [?]byte{0x00, 0xFF, 0xFE, 0x80, '\n', ';', '}', ')', '"', '#'}
			inject_at(&out, pos, fuzz_rng_pick(r, bad[:]))
		case 2:
			// Truncate at random offset.
			resize(&out, pos)
		case 3:
			// Delete a random slice.
			del := min(fuzz_rng_range(r, 1, 32), len(out) - pos)
			remove_range(&out, pos, pos + del)
		case 4:
			// Duplicate a chunk.
			chunk := min(fuzz_rng_range(r, 1, 48), len(out) - pos)
			if len(out) + chunk < 32768 {
				tmp := make([]byte, chunk, context.temp_allocator)
				copy(tmp, out[pos:pos + chunk])
				dst := fuzz_rng_int(r, len(out))
				inject_at_elems(&out, dst, ..tmp)
			}
		case:
			// Insert a directive or keyword.
			tok := fuzz_rng_bool(r, 1, 2) ? fuzz_rng_pick(r, FUZZ_DIRECTIVES[:]) : fuzz_rng_pick(r, FUZZ_KEYWORDS[:])
			inject_at_elems(&out, pos, ..(transmute([]byte)tok))
		}
	}
	return out[:]
}

fuzz_crash_mutate_lines :: proc(r: ^Fuzz_Rng, corpus: [][]byte) -> []byte {
	if len(corpus) == 0 {
		return fuzz_crash_malformed_lex(r)
	}
	src := string(fuzz_rng_pick(r, corpus))
	raw_lines := strings.split_lines(src, context.temp_allocator)
	lines: [dynamic]string
	for line in raw_lines {
		append(&lines, line)
	}
	edits := fuzz_rng_range(r, 2, 12)
	for _ in 0 ..< edits {
		if len(lines) == 0 {
			append(&lines, "module t")
			continue
		}
		op := fuzz_rng_int(r, 5)
		idx := fuzz_rng_int(r, len(lines))
		switch op {
		case 0:
			ordered_remove(&lines, idx)
		case 1:
			other := fuzz_rng_int(r, len(lines))
			lines[idx], lines[other] = lines[other], lines[idx]
		case 2:
			if len(lines) < 512 {
				inject_at(&lines, idx, lines[idx])
			}
		case 3:
			inject_at(&lines, idx, fmt.tprintf("\t%s %s %s",
				fuzz_rng_pick(r, FUZZ_DIRECTIVES[:]),
				fuzz_rng_pick(r, FUZZ_KEYWORDS[:]),
				fuzz_rng_pick(r, FUZZ_TYPES[:])))
		case:
			// Splice a line from another corpus file.
			other_src := string(fuzz_rng_pick(r, corpus))
			other_lines := strings.split_lines(other_src, context.temp_allocator)
			if len(other_lines) > 0 {
				inject_at(&lines, idx, fuzz_rng_pick(r, other_lines))
			}
		}
	}
	return transmute([]byte)strings.join(lines[:], "\n")
}

fuzz_crash_splice :: proc(r: ^Fuzz_Rng, corpus: [][]byte) -> []byte {
	if len(corpus) < 2 {
		return fuzz_crash_mutate_bytes(r, corpus)
	}
	a := fuzz_rng_pick(r, corpus)
	b := fuzz_rng_pick(r, corpus)
	cut_a := fuzz_rng_int(r, len(a) + 1)
	cut_b := fuzz_rng_int(r, len(b) + 1)
	out := make([dynamic]byte, 0, cut_a + (len(b) - cut_b) + 32)
	append(&out, ..a[:cut_a])
	append(&out, '\n')
	if fuzz_rng_bool(r, 1, 2) {
		tok := fuzz_rng_pick(r, FUZZ_DIRECTIVES[:])
		append(&out, ..(transmute([]byte)tok))
		append(&out, ' ')
	}
	append(&out, ..b[cut_b:])
	return out[:]
}

fuzz_crash_generate :: proc(case_seed: u64, corpus: [][]byte) -> []byte {
	r := fuzz_rng_make(case_seed ~ 0xC4A5_4000_1234_5678)
	switch case_seed % 10 {
	case 0:
		return fuzz_crash_malformed_lex(&r)
	case 1:
		return fuzz_crash_deep_nesting(&r)
	case 2:
		return fuzz_crash_metaprogramming(&r)
	case 3:
		return fuzz_crash_simd(&r)
	case 4:
		return fuzz_crash_switch(&r)
	case 5:
		return fuzz_crash_generics(&r)
	case 6:
		return fuzz_crash_constructs(&r)
	case 7:
		return fuzz_crash_mutate_bytes(&r, corpus)
	case 8:
		return fuzz_crash_mutate_lines(&r, corpus)
	case:
		return fuzz_crash_splice(&r, corpus)
	}
}

// ---------------------------------------------------------------------------
// Part B: Differential optimizer & backend fuzzer (CSmith-style)
// ---------------------------------------------------------------------------

fuzz_diff_int_expr :: proc(r: ^Fuzz_Rng, b: ^strings.Builder, var_count: int, depth: int) {
	if depth <= 0 || fuzz_rng_bool(r, 1, 3) {
		k := fuzz_rng_int(r, 4)
		switch k {
		case 0, 1, 2:
			fmt.sbprintf(b, "v%d", fuzz_rng_int(r, var_count))
		case:
			fmt.sbprintf(b, "i64(%d)", fuzz_rng_range(r, -251, 251))
		}
		return
	}
	op := fuzz_rng_int(r, 10)
	switch op {
	case 0:
		strings.write_byte(b, '(')
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_string(b, " + ")
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_byte(b, ')')
	case 1:
		strings.write_byte(b, '(')
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_string(b, " - ")
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_byte(b, ')')
	case 2:
		strings.write_byte(b, '(')
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_string(b, " * ")
		fmt.sbprintf(b, "i64(%d)", fuzz_rng_range(r, -19, 19))
		strings.write_byte(b, ')')
	case 3:
		strings.write_byte(b, '(')
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_string(b, " & ")
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_byte(b, ')')
	case 4:
		strings.write_byte(b, '(')
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_string(b, " | ")
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_byte(b, ')')
	case 5:
		strings.write_byte(b, '(')
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_string(b, " ~ ")
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_byte(b, ')')
	case 6:
		// Masked left shift on u64, then cast back to i64.
		strings.write_string(b, "i64(u64(")
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		fmt.sbprintf(b, ") << u64(v%d & 31))", fuzz_rng_int(r, var_count))
	case 7:
		// Masked arithmetic or logical right shift.
		if fuzz_rng_bool(r, 1, 2) {
			strings.write_byte(b, '(')
			fuzz_diff_int_expr(r, b, var_count, depth - 1)
			fmt.sbprintf(b, " >> u64(v%d & 31))", fuzz_rng_int(r, var_count))
		} else {
			strings.write_string(b, "i64(u64(")
			fuzz_diff_int_expr(r, b, var_count, depth - 1)
			fmt.sbprintf(b, ") >> u64(v%d & 31))", fuzz_rng_int(r, var_count))
		}
	case 8:
		// Safe signed or unsigned division / remainder (never 0, never MIN / -1).
		lhs := fuzz_rng_int(r, var_count)
		rhs := fuzz_rng_int(r, var_count)
		sub := fuzz_rng_int(r, 4)
		switch sub {
		case 0:
			fmt.sbprintf(b, "(v%d / ((v%d & 15) + 1))", lhs, rhs)
		case 1:
			fmt.sbprintf(b, "(v%d %% ((v%d & 15) + 1))", lhs, rhs)
		case 2:
			fmt.sbprintf(b, "(v%d / -((v%d & 7) + 2))", lhs, rhs)
		case:
			fmt.sbprintf(b, "i64(u64(v%d) %% u64((v%d & 15) + 1))", lhs, rhs)
		}
	case:
		// Ternary expression.
		a := fuzz_rng_int(r, var_count)
		c := fuzz_rng_int(r, var_count)
		cmp := fuzz_rng_pick(r, ([]string{"<", "<=", ">", ">=", "==", "!="}))
		fmt.sbprintf(b, "(v%d %s v%d ? ", a, cmp, c)
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_string(b, " : ")
		fuzz_diff_int_expr(r, b, var_count, depth - 1)
		strings.write_byte(b, ')')
	}
}

fuzz_diff_generate :: proc(case_seed: u64) -> string {
	r := fuzz_rng_make(case_seed ~ 0xD1FF_BEEF_CAFE_0001)
	b := strings.builder_make()

	int_vars :: 20
	flt_vars :: 8

	fmt.sbprintf(&b, "module fuzz_diff_%d\n\n", case_seed)
	strings.write_string(&b, "import \"base:intrinsics\"\n\n")

	// Value structs: <= 16B (Tiny, Small) and > 16B (Big, Mixed).
	strings.write_string(&b, `Tiny :: struct {
	x: i32,
	y: u16,
	z: u8,
	w: i8,
}

Small :: struct {
	a: i64,
	b: i64,
}

Big :: struct {
	a: i64,
	b: i64,
	c: i64,
	d: i64,
}

Mixed :: struct {
	k:     i64,
	f:     f64,
	tag:   u32,
	flags: u32,
}

Payload :: union {
	i64,
	Small,
	f64,
}

Flags :: bit_set[0 ..< 32; u32]

`)

	// Mix inlineable and #force_no_inline helpers to stress both inlining/SROA and call ABI/spilling.
	small_attr := fuzz_rng_bool(&r, 1, 2) ? "#force_no_inline " : ""
	big_attr := fuzz_rng_bool(&r, 1, 2) ? "#force_no_inline " : ""
	alias_attr := fuzz_rng_bool(&r, 1, 2) ? "#force_no_inline " : ""

	fmt.sbprintf(&b, `make_small :: %sproc(x, y: i64) -> Small {{
	return Small{{a = x * 3 + y, b = (x ~ y) - i64(%d)}}
}}

make_big :: %sproc(a, b, c, d: i64) -> Big {{
	return Big{{a = a + b, b = b ~ c, c = c - d, d = d + a * i64(%d)}}
}}

big_step :: %sproc(v: Big, k: i64) -> Big {{
	r := v
	r.a = (r.a + k) ~ (r.d >> 3)
	r.b = r.b - r.c + i64(%d)
	r.c = (r.c * 5) + (k & 255)
	r.d = r.d ~ r.a
	return r
}}

alias_mix :: %sproc(p: ^Small, q: ^Small, s: []i64, idx: int, k: i64) -> i64 {{
	old_pa := p.a
	p.a = old_pa + k
	q.b = q.b ~ p.a
	s[idx] = s[idx] + q.a - p.b
	return p.a + q.a + q.b + s[idx]
}}

payload_eval :: %sproc(item: ^Payload, delta: i64) -> i64 {{
	switch &inner in item^ {{
	case i64:
		inner = (inner + delta) ~ (delta << 3)
		return inner
	case Small:
		inner.a += delta
		inner.b = inner.b ~ inner.a
		return inner.a + inner.b
	case f64:
		inner = (inner + 0.5) * 0.75
		return i64(inner * 32.0)
	}}
	return delta
}}

wide_step :: %sproc(acc: u128, a: i64, b: i64) -> u128 {{
	left := u128(u64(a)) | (u128(u64(b)) << 64)
	prod := u128(u64(a) & 0xFFFFFFFF) * u128(u64(b) & 0xFFFFFFFF)
	shifted := (acc << u128(u64(a) & 31)) ~ (acc >> u128((u64(b) & 31) + 1))
	denom := u128((u64(a ~ b) & 255) + 1)
	quot := (left + prod) / denom
	rem := (left ~ prod) %% denom
	signed_a := i128(a) * i128(b & 1023) - i128(b)
	signed_d := i128((b & 15) + 1)
	signed_q := signed_a / signed_d
	return (acc + shifted + quot + rem) ~ u128(signed_q)
}}

pressure_call :: #force_no_inline proc(a, b, c, d, e, f: i64, x, y: f64) -> i64 {{
	t := (a ~ (b * 3)) + (c - d) + ((e & 0xFFFF) | (f & 0xFF))
	fx := (x * 0.5 + y * 0.25)
	return t + i64(fx * 16.0)
}}

multi_op :: proc(a, b: i64) -> (i64, i64, bool) {{
	if (a ~ b) & 1 == 0 {{
		return a + b * 2, a - b, true
	}}
	return a ~ b, (a & 0xFF) + (b & 0xFF), false
}}

side_effect_pred :: proc(acc: ^i64, k: i64) -> bool {{
	acc^ = acc^ * 3 + k + 1
	return (acc^ & 1) == 0
}}

defer_work :: proc(start: i64) -> i64 {{
	acc := start
	for step in 0..<5 {{
		defer acc = acc + i64(step) * 7 + 3
		if step == 2 {{
			defer acc = acc ~ 0x5A
			continue
		}}
		if step == 4 {{
			defer acc = acc - 11
			break
		}}
		acc = (acc * 5) ~ i64(step + 1)
	}}
	return acc
}}

`, small_attr, fuzz_rng_range(&r, 1, 97),
		big_attr, fuzz_rng_range(&r, 2, 13),
		big_attr, fuzz_rng_range(&r, 1, 61),
		alias_attr, small_attr, big_attr)

	strings.write_string(&b, "entry :: proc() -> i64 {\n")

	// 20 live i64 locals.
	for i in 0 ..< int_vars {
		fmt.sbprintf(&b, "\tv%d: i64 = %d\n", i, fuzz_rng_range(&r, -500, 500))
	}
	// Narrow integer locals for truncation / sign-extension / unsigned casts.
	fmt.sbprintf(&b, "\tn0: i32 = %d\n", fuzz_rng_range(&r, -200, 200))
	fmt.sbprintf(&b, "\tn1: u32 = %d\n", fuzz_rng_range(&r, 1, 400))
	fmt.sbprintf(&b, "\tn2: i16 = %d\n", fuzz_rng_range(&r, -100, 100))
	fmt.sbprintf(&b, "\tn3: u8 = %d\n", fuzz_rng_range(&r, 1, 250))

	// 8 live f64 locals initialized to clean exact binary fractions (multiples of 0.25).
	for i in 0 ..< flt_vars {
		num := fuzz_rng_range(&r, -32, 32)
		if num == 0 do num = 3
		fmt.sbprintf(&b, "\tf%d: f64 = f64(%d) * 0.25\n", i, num)
	}

	// Local structs, fixed arrays, and sub-slice.
	fmt.sbprintf(&b, "\ts1 := make_small(v0, v1)\n")
	fmt.sbprintf(&b, "\ts2 := make_small(v2, v3)\n")
	fmt.sbprintf(&b, "\tb1 := make_big(v4, v5, v6, v7)\n")
	fmt.sbprintf(&b, "\tt1 := Tiny{{x = n0, y = u16(n1 & 0xFFFF), z = n3, w = i8(n2 & 127)}}\n")
	fmt.sbprintf(&b, "\tm1 := Mixed{{k = v8, f = f0, tag = n1, flags = u32(n3)}}\n")
	strings.write_string(&b, "\tarr: [16]i64\n")
	strings.write_string(&b, "\tfor k in 0..<16 { arr[k] = i64(k * 13 + 7) ~ v0 }\n")
	strings.write_string(&b, "\tsl := arr[2:14]\n")
	strings.write_string(&b, "\tfarr: [8]f64\n")
	strings.write_string(&b, "\tfor k in 0..<8 { farr[k] = f0 + f64(k) * 0.5 }\n")
	strings.write_string(&b, "\twide_acc: u128 = u128(0x123456789ABCDEF0) | (u128(0xFEDCBA9876543210) << 64)\n")
	strings.write_string(&b, "\tflag_set: Flags = {1, 5, 11, 27}\n")
	strings.write_string(&b, "\tpayload: Payload = s1\n")

	// Emit 2 to 3 nested loop groups with rich control flow and register pressure.
	loop_groups := fuzz_rng_range(&r, 2, 3)
	for g in 0 ..< loop_groups {
		outer_n := fuzz_rng_range(&r, 4, 6)
		inner_n := fuzz_rng_range(&r, 3, 5)
		fmt.sbprintf(&b, "\touter_%d: for i in 0..<%d {{\n", g, outer_n)
		fmt.sbprintf(&b, "\t\tfor j in 0..<%d {{\n", inner_n)

		// 1. Random integer assignments across the 20 live variables.
		stmts := fuzz_rng_range(&r, 6, 12)
		for _ in 0 ..< stmts {
			dst := fuzz_rng_int(&r, int_vars)
			fmt.sbprintf(&b, "\t\t\tv%d = ", dst)
			fuzz_diff_int_expr(&r, &b, int_vars, fuzz_rng_range(&r, 1, 2))
			strings.write_byte(&b, '\n')
		}

		// 2. Narrow type casts, truncations, sign/zero extensions.
		fmt.sbprintf(&b, "\t\t\tn0 = i32(v%d) + i32(n2) - i32(n3)\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tn1 = (u32(v%d) >> u32(n3 & 15)) ~ (u32(n0) << u32(n1 & 7))\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tn2 = i16((i32(n2) + i32(i) - i32(j)) ~ i32(n1 & 255))\n")
		fmt.sbprintf(&b, "\t\t\tn3 = u8((u32(n3) + u32(n1) + 17) & 255)\n")
		fmt.sbprintf(&b, "\t\t\tv%d += i64(n0) + i64(n1) + i64(n2) + i64(n3)\n", fuzz_rng_int(&r, int_vars))

		// 3. Bounded f64 arithmetic across all 8 float locals (never overflows or NaNs).
		for _ in 0 ..< 4 {
			fd := fuzz_rng_int(&r, flt_vars)
			fa := fuzz_rng_int(&r, flt_vars)
			fb := fuzz_rng_int(&r, flt_vars)
			fop := fuzz_rng_int(&r, 4)
			switch fop {
			case 0:
				fmt.sbprintf(&b, "\t\t\tf%d = f%d + f%d * 0.25\n", fd, fa, fb)
			case 1:
				fmt.sbprintf(&b, "\t\t\tf%d = f%d - f%d * 0.5\n", fd, fa, fb)
			case 2:
				fmt.sbprintf(&b, "\t\t\tf%d = (f%d * f%d) / (f%d * f%d + 2.0)\n", fd, fa, fb, fa, fa)
			case:
				fmt.sbprintf(&b, "\t\t\tf%d = (f%d + f64(i - j) * 0.5) / (f%d * f%d + 1.5)\n", fd, fa, fb, fb)
			}
			// Keep magnitude safely bounded so repeated multiplies cannot hit Inf.
			fmt.sbprintf(&b, "\t\t\tif f%d > 512.0 || f%d < -512.0 {{ f%d = f%d * 0.0625 }}\n", fd, fd, fd, fd)
		}
		fmt.sbprintf(&b, "\t\t\tfarr[(i + j) & 7] = f%d + f%d\n", fuzz_rng_int(&r, flt_vars), fuzz_rng_int(&r, flt_vars))
		fmt.sbprintf(&b, "\t\t\tv%d += i64(f%d * 16.0)\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, flt_vars))

		// 4. Dense switch (8..11 cases -> jump tables in release mode).
		sw_cases := fuzz_rng_range(&r, 8, 11)
		sw_var := fuzz_rng_int(&r, int_vars)
		fmt.sbprintf(&b, "\t\t\tswitch (int(v%d) + i * 3 + j) & 15 {{\n", sw_var)
		for c in 0 ..< sw_cases {
			target := fuzz_rng_int(&r, int_vars)
			other := fuzz_rng_int(&r, int_vars)
			fmt.sbprintf(&b, "\t\t\tcase %d:\n\t\t\t\tv%d = (v%d + i64(%d)) ~ v%d\n", c, target, target, c * 17 + 5, other)
		}
		fmt.sbprintf(&b, "\t\t\tcase:\n\t\t\t\tv%d = v%d - i64(i + j + 1)\n\t\t\t}}\n",
			fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))

		// 5. Sparse switch with ranges and multi-value cases.
		fmt.sbprintf(&b, "\t\t\tswitch (i * 5 + j) & 7 {{\n")
		fmt.sbprintf(&b, "\t\t\tcase 0..=2:\n\t\t\t\tv%d += v%d & 255\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tcase 3, 5, 7:\n\t\t\t\tv%d -= v%d & 127\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tcase:\n\t\t\t\tv%d ~= i64(n1)\n\t\t\t}}\n", fuzz_rng_int(&r, int_vars))

		// 6. Nested if/else with short-circuit && and || calling side_effect_pred.
		se_var := fuzz_rng_int(&r, int_vars)
		cmp_var := fuzz_rng_int(&r, int_vars)
		fmt.sbprintf(&b, "\t\t\tif (v%d & 1) == 0 && side_effect_pred(&v%d, i64(i + j)) {{\n", cmp_var, se_var)
		fmt.sbprintf(&b, "\t\t\t\tv%d = (v%d + v%d) ~ i64(i * 11)\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\t}} else if (v%d & 2) != 0 || side_effect_pred(&v%d, i64(j - i)) {{\n", cmp_var, se_var)
		fmt.sbprintf(&b, "\t\t\t\tv%d = (v%d - v%d) + i64(j * 13)\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\t}} else {{\n")
		fmt.sbprintf(&b, "\t\t\t\tv%d = v%d ~ i64(n0)\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		strings.write_string(&b, "\t\t\t}\n")

		// 7. Value structs (<= 16B and > 16B), aliasing pointer writes, and slice mutations.
		fmt.sbprintf(&b, "\t\t\tp1 := ((i + j) & 1) == 0 ? &s1 : &s2\n")
		fmt.sbprintf(&b, "\t\t\tp2 := &s1\n")
		fmt.sbprintf(&b, "\t\t\tp1.a += v%d & 1023\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tp2.b ~= p1.a\n")
		fmt.sbprintf(&b, "\t\t\tv%d += alias_mix(p1, p2, sl, (i + j) %% len(sl), v%d & 511)\n",
			fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\ts2 = make_small(s1.b, v%d)\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tb1 = big_step(b1, v%d)\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tt1.x = t1.x + i32(i - j)\n")
		fmt.sbprintf(&b, "\t\t\tt1.y = u16((u32(t1.y) + u32(n3)) & 0xFFFF)\n")
		fmt.sbprintf(&b, "\t\t\tm1.k = m1.k ~ b1.c\n")
		fmt.sbprintf(&b, "\t\t\tm1.f = (m1.f + f%d) * 0.5\n", fuzz_rng_int(&r, flt_vars))
		fmt.sbprintf(&b, "\t\t\tarr[(i * 3 + j) & 15] = s1.a + b1.d + sl[(i + j) %% len(sl)]\n")

		// 8. High-pressure #force_no_inline call & multi-return jump-threading call.
		fmt.sbprintf(&b, "\t\t\tv%d += pressure_call(v%d, v%d, v%d, v%d, v%d, v%d, f%d, f%d)\n",
			fuzz_rng_int(&r, int_vars),
			fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars),
			fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars),
			fuzz_rng_int(&r, flt_vars), fuzz_rng_int(&r, flt_vars))
		fmt.sbprintf(&b, "\t\t\tmr0, mr1, mr_ok := multi_op(v%d, v%d)\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tif mr_ok {{ v%d += mr0 }} else {{ v%d ~= mr1 }}\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))

		// 8b. u128/i128 arithmetic, tagged union mutation & switch, bit_set ops,
		// bit intrinsics (bswap/clz/ctz), float min/max, and #simd[16]u8 == + bits().
		fmt.sbprintf(&b, "\t\t\twide_acc = wide_step(wide_acc, v%d, v%d)\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tbw := u64(v%d)\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tv%d ~= i64(intrinsics.byte_swap(bw)) + i64(intrinsics.byte_swap(u32(bw))) + i64(intrinsics.byte_swap(u16(bw)))\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tv%d += i64(intrinsics.count_leading_zeros(bw)) + i64(intrinsics.count_trailing_zeros(bw)) + i64(intrinsics.count_leading_zeros(u32(bw & 255))) + i64(intrinsics.count_trailing_zeros(u16(bw & 15)))\n", fuzz_rng_int(&r, int_vars))
		fa_mm := fuzz_rng_int(&r, flt_vars)
		fb_mm := fuzz_rng_int(&r, flt_vars)
		fmt.sbprintf(&b, "\t\t\tf%d = f%d < f%d ? f%d : f%d\n", fuzz_rng_int(&r, flt_vars), fa_mm, fb_mm, fa_mm, fb_mm)
		fmt.sbprintf(&b, "\t\t\tf%d = f%d > f%d ? f%d : f%d\n", fuzz_rng_int(&r, flt_vars), fa_mm, fb_mm, fa_mm, fb_mm)
		fmt.sbprintf(&b, "\t\t\tsv_a := #simd[16]u8{{u8(v0), u8(v1), u8(v2), u8(v3), u8(v4), u8(v5), u8(v6), u8(v7), u8(n3), u8(i), u8(j), 0, 1, 2, 3, 4}}\n")
		fmt.sbprintf(&b, "\t\t\tsv_b := #simd[16]u8{{u8(v0), u8(v2), u8(v2), u8(v4), u8(v4), u8(v6), u8(v6), u8(v7), u8(n3), u8(j), u8(j), 0, 9, 2, 8, 4}}\n")
		fmt.sbprintf(&b, "\t\t\tsv_eq := sv_a == sv_b\n")
		fmt.sbprintf(&b, "\t\t\tv%d += i64(transmute(u16)bits(sv_eq)) + i64(transmute(u16)bits(sv_a)) + i64(card(bits(sv_eq)))\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tswitch (i + j) %% 3 {{\n")
		fmt.sbprintf(&b, "\t\t\tcase 0: payload = v%d\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tcase 1: payload = s1\n")
		fmt.sbprintf(&b, "\t\t\tcase:   payload = f%d\n\t\t\t}}\n", fuzz_rng_int(&r, flt_vars))
		fmt.sbprintf(&b, "\t\t\tv%d ~= payload_eval(&payload, v%d & 255)\n", fuzz_rng_int(&r, int_vars), fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tswitch pv in payload {{\n")
		fmt.sbprintf(&b, "\t\t\tcase i64:   v%d += pv & 1023\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tcase Small: v%d += pv.a ~ pv.b\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tcase f64:   v%d += i64(pv * 8.0)\n\t\t\t}}\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tbit_idx := int((u64(v%d) + u64(i * 7 + j)) & 31)\n", fuzz_rng_int(&r, int_vars))
		fmt.sbprintf(&b, "\t\t\tif bit_idx in flag_set {{ flag_set -= {{bit_idx}} }} else {{ flag_set += {{bit_idx}} }}\n")
		fmt.sbprintf(&b, "\t\t\tif card(flag_set) > 0 {{ v%d += i64(flag_set.first + flag_set.last + card(flag_set)) }}\n", fuzz_rng_int(&r, int_vars))

		// 9. Scoped defer + conditional continue/break.
		dvar := fuzz_rng_int(&r, int_vars)
		fmt.sbprintf(&b, "\t\t\t{{\n\t\t\t\tdefer v%d = v%d + i64(i + 1)\n", dvar, dvar)
		fmt.sbprintf(&b, "\t\t\t\tif i == %d && j == %d {{ continue }}\n", outer_n - 1, inner_n - 1)
		fmt.sbprintf(&b, "\t\t\t\tv%d = v%d ~ i64(j + 3)\n\t\t\t}}\n", dvar, dvar)
		if g > 0 {
			fmt.sbprintf(&b, "\t\t\tif i == %d && j == %d {{ continue outer_%d }}\n", outer_n - 2, inner_n - 1, g)
		}
		fmt.sbprintf(&b, "\t\t\tif i == %d && j == %d {{ break }}\n", outer_n - 1, inner_n - 2)

		strings.write_string(&b, "\t\t}\n")
		strings.write_string(&b, "\t}\n")
	}

	// Fold every single live variable, float, struct, and array into one deterministic u64 checksum.
	strings.write_string(&b, "\tchk: u64 = 0x9E3779B97F4A7C15\n")
	strings.write_string(&b, "\tchk = (chk * 1099511628211) ~ u64(defer_work(v0))\n")
	for i in 0 ..< int_vars {
		fmt.sbprintf(&b, "\tchk = (chk * 1099511628211) ~ u64(v%d)\n", i)
	}
	strings.write_string(&b, "\tchk = (chk * 1099511628211) ~ u64(n0) ~ u64(n1) ~ u64(n2) ~ u64(n3)\n")
	for i in 0 ..< flt_vars {
		// Normalize -0.0 to +0.0 before transmute just in case, while preserving all other IEEE-754 bits.
		fmt.sbprintf(&b, "\tchk = (chk * 1099511628211) ~ transmute(u64)(f%d == 0.0 ? 0.0 : f%d)\n", i, i)
	}
	strings.write_string(&b, "\tchk = (chk * 1099511628211) ~ u64(s1.a) ~ u64(s1.b) ~ u64(s2.a) ~ u64(s2.b)\n")
	strings.write_string(&b, "\tchk = (chk * 1099511628211) ~ u64(b1.a) ~ u64(b1.b) ~ u64(b1.c) ~ u64(b1.d)\n")
	strings.write_string(&b, "\tchk = (chk * 1099511628211) ~ u64(t1.x) ~ u64(t1.y) ~ u64(t1.z) ~ u64(t1.w)\n")
	strings.write_string(&b, "\tchk = (chk * 1099511628211) ~ u64(m1.k) ~ transmute(u64)(m1.f == 0.0 ? 0.0 : m1.f) ~ u64(m1.tag) ~ u64(m1.flags)\n")
	strings.write_string(&b, "\tfor k in 0..<16 { chk = (chk * 1099511628211) ~ u64(arr[k]) }\n")
	strings.write_string(&b, "\tfor k in 0..<8 { chk = (chk * 1099511628211) ~ transmute(u64)(farr[k] == 0.0 ? 0.0 : farr[k]) }\n")
	strings.write_string(&b, "\tchk = (chk * 1099511628211) ~ u64(wide_acc) ~ u64(wide_acc >> 64)\n")
	strings.write_string(&b, "\tchk = (chk * 1099511628211) ~ u64(transmute(u32)flag_set)\n")
	strings.write_string(&b, "\tfor flag in flag_set { chk = (chk * 31) + u64(flag) + 1 }\n")
	strings.write_string(&b, "\treturn i64(chk)\n")
	strings.write_string(&b, "}\n\n")

	// Compile-time #run SSA interpreter check of the exact same entry() procedure.
	strings.write_string(&b, "ct_entry :: proc() -> i64 {\n")
	strings.write_string(&b, "\tCT :: #run entry()\n")
	strings.write_string(&b, "\treturn CT\n")
	strings.write_string(&b, "}\n")

	return strings.to_string(b)
}

fuzz_load_corpus :: proc() -> [][]byte {
	entries, ok := entries_sorted("tests")
	if !ok {
		return nil
	}
	corpus: [dynamic][]byte
	for entry in entries {
		if entry.type != .Regular || !strings.has_suffix(entry.name, ".fm") {
			continue
		}
		path := fmt.tprintf("tests/%s", entry.name)
		data, err := os.read_entire_file(path, context.allocator)
		if err == nil && len(data) > 0 && len(data) <= 32768 {
			append(&corpus, data)
		}
	}
	return corpus[:]
}

// Checks whether a compiled binary is already up to date with every file in src/.
fuzz_binary_fresh :: proc(binary_path: string) -> bool {
	bin_info, bin_err := os.stat(binary_path, context.allocator)
	if bin_err != nil {
		return false
	}
	entries, ok := entries_sorted("src")
	if !ok {
		return false
	}
	for entry in entries {
		if entry.type != .Regular {
			continue
		}
		if strings.has_suffix(entry.name, ".c") || strings.has_suffix(entry.name, ".h") || strings.has_suffix(entry.name, ".s") {
			if time.diff(bin_info.modification_time, entry.modification_time) > 0 {
				return false
			}
		}
	}
	return true
}

fuzz :: proc(options: Fuzz_Options) -> bool {
	if error := os.make_directory_all(FUZZ_FOLDER); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create %s: %v", FUZZ_FOLDER, error)
		return false
	}

	sources := sources_collect() or_return
	clang_bin := strings.clone(compiler_path_for("clang"))
	chibicc_bin := strings.clone(compiler_path_for("chibicc"))
	if !fuzz_binary_fresh(clang_bin) {
		compiler_build(.Clang, false, sources) or_return
	}
	when ODIN_OS != .Windows {
		if !fuzz_binary_fresh(chibicc_bin) {
			compiler_build(.Chibicc, false, sources) or_return
		}
	}
	if options.sanitize && !fuzz_binary_fresh(SANITIZE_COMPILER) {
		sanitize_build() or_return
	}

	crash_bin := options.sanitize ? SANITIZE_COMPILER : clang_bin

	corpus := fuzz_load_corpus()
	out_path := FUZZ_FOLDER + "/out"

	// -----------------------------------------------------------------------
	// Phase A: Crash fuzzer
	// -----------------------------------------------------------------------
	crash_compiled := 0
	crash_rejected := 0
	for i in 0 ..< options.count {
		free_all(context.temp_allocator)
		case_seed := options.seed + u64(i)
		input := fuzz_crash_generate(case_seed, corpus)
		path := fmt.tprintf("%s/crash_%d.fm", FUZZ_FOLDER, case_seed)
		if err := os.write_entire_file(path, input); err != nil {
			fmt.eprintfln("formula: cannot write %s: %v", path, err)
			return false
		}

		// Always check debug and --release; every 5th seed also exercises chunked parallel lex/parse.
		cmds := make([dynamic][]string, 0, 3, context.temp_allocator)
		append(&cmds, []string{crash_bin, "code", path})
		append(&cmds, []string{crash_bin, "--release", "code", path})
		if i % 5 == 0 {
			append(&cmds, []string{crash_bin, "--threads", "4", "--chunk-tokens", "16", "--schedule-seed", fmt.tprint(case_seed), "code", path})
		}

		for cmd in cmds {
			state, out, timed_out, ok := fuzz_command_to_file(cmd, out_path)
			if !ok {
				return false
			}
			text := string(out)
			bad_exit := !state.exited || (state.exit_code != 0 && state.exit_code != 1)
			if timed_out || bad_exit || fuzz_has_sanitizer_error(text) {
				fmt.eprintfln("formula: CRASH FUZZER FAILURE on seed %d", case_seed)
				fmt.eprintfln("  file:    %s", path)
				fmt.eprintfln("  command: %s", strings.join(cmd, " "))
				fmt.eprintfln("  repro:   odin run tools/formula -- fuzz --count 1 --seed %d%s", case_seed, options.sanitize ? " --sanitize" : "")
				fmt.eprintfln("  state:   exited=%v exit_code=%d timed_out=%v", state.exited, state.exit_code, timed_out)
				fmt.eprintfln("  output:\n%s", text)
				return false
			}
			if len(cmd) == 3 && cmd[1] == "code" {
				if state.exit_code == 0 {
					crash_compiled += 1
				} else {
					crash_rejected += 1
				}
			}
		}
		_ = os.remove(path)
	}
	fmt.printfln("formula: crash fuzzer passed %d seeds (seed %d..%d, compiled=%d, rejected=%d, sanitize=%v)",
		options.count, options.seed, options.seed + u64(options.count) - 1, crash_compiled, crash_rejected, options.sanitize)

	// -----------------------------------------------------------------------
	// Phase B: Differential optimizer & backend fuzzer
	// -----------------------------------------------------------------------
	code_checked := 0
	for i in 0 ..< options.count {
		free_all(context.temp_allocator)
		case_seed := options.seed + u64(i)
		program_src := fuzz_diff_generate(case_seed)
		path := fmt.tprintf("%s/diff_%d.fm", FUZZ_FOLDER, case_seed)
		if err := os.write_entire_file(path, transmute([]byte)program_src); err != nil {
			fmt.eprintfln("formula: cannot write %s: %v", path, err)
			return false
		}

		Run_Target :: struct {
			label: string,
			cmd:   []string,
		}
		targets := make([dynamic]Run_Target, 0, 5, context.temp_allocator)
		append(&targets, Run_Target{"clang debug", []string{clang_bin, "run", path, "entry"}})
		append(&targets, Run_Target{"#run interp", []string{clang_bin, "run", path, "ct_entry"}})
		append(&targets, Run_Target{"clang --release", []string{clang_bin, "--release", "run", path, "entry"}})
		when ODIN_OS != .Windows {
			append(&targets, Run_Target{"chibicc --release", []string{chibicc_bin, "--release", "run", path, "entry"}})
		}
		if options.sanitize {
			append(&targets, Run_Target{"sanitize --release", []string{SANITIZE_COMPILER, "--release", "run", path, "entry"}})
		}

		expected := ""
		for target, t_idx in targets {
			state, out, timed_out, ok := fuzz_command_to_file(target.cmd, out_path)
			if !ok {
				return false
			}
			text := strings.trim_space(string(out))
			if timed_out || !state.exited || state.exit_code != 0 || fuzz_has_sanitizer_error(text) {
				fmt.eprintfln("formula: DIFFERENTIAL FUZZER FAILURE on seed %d (%s)", case_seed, target.label)
				fmt.eprintfln("  file:    %s", path)
				fmt.eprintfln("  command: %s", strings.join(target.cmd, " "))
				fmt.eprintfln("  repro:   odin run tools/formula -- fuzz --count 1 --seed %d%s", case_seed, options.sanitize ? " --sanitize" : "")
				fmt.eprintfln("  state:   exited=%v exit_code=%d timed_out=%v", state.exited, state.exit_code, timed_out)
				fmt.eprintfln("  output:\n%s", text)
				return false
			}
			if t_idx == 0 {
				expected = text
			} else if text != expected {
				fmt.eprintfln("formula: DIFFERENTIAL MISMATCH on seed %d!", case_seed)
				fmt.eprintfln("  file:             %s", path)
				fmt.eprintfln("  repro:            odin run tools/formula -- fuzz --count 1 --seed %d%s", case_seed, options.sanitize ? " --sanitize" : "")
				fmt.eprintfln("  clang debug:      %s", expected)
				fmt.eprintfln("  %s: %s", target.label, text)
				return false
			}
		}

		// Verify byte-identical --release code between clang and chibicc AND
		// parallel schedule determinism (--threads 1 vs --threads 16 --chunk-tokens 16 --schedule-seed).
		when ODIN_OS != .Windows {
			if i % 5 == 0 || options.count <= 20 {
				code_checked += 1
				s_clang, o_clang, t_clang, ok_c := fuzz_command_to_file({clang_bin, "--release", "code", path}, FUZZ_FOLDER + "/code-clang")
				if !ok_c do return false
				s_chibi, o_chibi, t_chibi, ok_b := fuzz_command_to_file({chibicc_bin, "--release", "code", path}, FUZZ_FOLDER + "/code-chibicc")
				if !ok_b do return false
				if t_clang || t_chibi || s_clang.exit_code != 0 || s_chibi.exit_code != 0 {
					fmt.eprintfln("formula: CODE GEN FAILURE on seed %d (file %s)", case_seed, path)
					return false
				}
				if !outputs_same(path, "fuzz release code of clang and chibicc", o_clang, o_chibi) {
					fmt.eprintfln("  repro: odin run tools/formula -- fuzz --count 1 --seed %d%s", case_seed, options.sanitize ? " --sanitize" : "")
					return false
				}

				// Parallel schedule determinism gauntlet (debug + release).
				seed_str := fmt.tprint(case_seed)
				s_r1, o_r1, t_r1, ok_r1 := fuzz_command_to_file({clang_bin, "--release", "--threads", "1", "code", path}, FUZZ_FOLDER + "/code-t1")
				if !ok_r1 do return false
				s_r16, o_r16, t_r16, ok_r16 := fuzz_command_to_file({clang_bin, "--release", "--threads", "16", "--chunk-tokens", "16", "--schedule-seed", seed_str, "code", path}, FUZZ_FOLDER + "/code-t16")
				if !ok_r16 do return false
				if t_r1 || t_r16 || s_r1.exit_code != 0 || s_r16.exit_code != 0 {
					fmt.eprintfln("formula: SCHEDULE RELEASE CODE GEN FAILURE on seed %d (file %s)", case_seed, path)
					return false
				}
				if !outputs_same(path, "fuzz release code (--threads 1 vs --threads 16 shuffled)", o_r1, o_r16) {
					fmt.eprintfln("  repro: odin run tools/formula -- fuzz --count 1 --seed %d%s", case_seed, options.sanitize ? " --sanitize" : "")
					return false
				}

				s_d1, o_d1, t_d1, ok_d1 := fuzz_command_to_file({clang_bin, "--threads", "1", "code", path}, FUZZ_FOLDER + "/code-d1")
				if !ok_d1 do return false
				s_d16, o_d16, t_d16, ok_d16 := fuzz_command_to_file({clang_bin, "--threads", "16", "--chunk-tokens", "16", "--schedule-seed", seed_str, "code", path}, FUZZ_FOLDER + "/code-d16")
				if !ok_d16 do return false
				if t_d1 || t_d16 || s_d1.exit_code != 0 || s_d16.exit_code != 0 {
					fmt.eprintfln("formula: SCHEDULE DEBUG CODE GEN FAILURE on seed %d (file %s)", case_seed, path)
					return false
				}
				if !outputs_same(path, "fuzz debug code (--threads 1 vs --threads 16 shuffled)", o_d1, o_d16) {
					fmt.eprintfln("  repro: odin run tools/formula -- fuzz --count 1 --seed %d%s", case_seed, options.sanitize ? " --sanitize" : "")
					return false
				}
			}
		}

		_ = os.remove(path)
	}

	fmt.printfln("formula: differential fuzzer passed %d seeds (seed %d..%d, clang==chibicc code checks=%d, sanitize=%v)",
		options.count, options.seed, options.seed + u64(options.count) - 1, code_checked, options.sanitize)
	return true
}
