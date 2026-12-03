package formula_tool

import "core:crypto/hash"
import "core:encoding/hex"
import "core:fmt"
import "core:os"
import "core:strings"
import "core:time"

// Formats a SHA-256 hex digest of `data` (used alongside byte equality).
sha256_hex :: proc(data: []byte) -> string {
	digest := hash.hash_bytes(.SHA256, data)
	return strings.to_lower(string(hex.encode(digest)))
}

// Verifies the ELF64 `.symtab` of `stage2` contains the expected self-hosted
// compiler procedure symbols.
selfhost_elf_symbols_check :: proc(bytes: []byte) -> bool {
	if len(bytes) < 64 || bytes[0] != 0x7F || bytes[1] != 'E' || bytes[2] != 'L' || bytes[3] != 'F' {
		fmt.eprintln("formula: selfhost stage2 has no ELF64 header")
		return false
	}
	shoff := int(read_u64(bytes, 40))
	shnum := read_u16(bytes, 60)
	if shoff <= 0 || shnum < 6 || shoff + shnum * 64 > len(bytes) {
		fmt.eprintln("formula: selfhost stage2 has malformed ELF64 section headers")
		return false
	}
	// Section 3 is .strtab, section 4 is .symtab.
	strtab_off := int(read_u64(bytes, shoff + 3 * 64 + 24))
	strtab_size := int(read_u64(bytes, shoff + 3 * 64 + 32))
	symtab_off := int(read_u64(bytes, shoff + 4 * 64 + 24))
	symtab_size := int(read_u64(bytes, shoff + 4 * 64 + 32))
	if strtab_off + strtab_size > len(bytes) || symtab_off + symtab_size > len(bytes) {
		fmt.eprintln("formula: selfhost stage2 .strtab/.symtab runs past file")
		return false
	}
	required := [5]string{"main", "tokenize", "parse_file", "check_program", "compile_to_elf"}
	seen: [5]bool
	for off := symtab_off; off + 24 <= symtab_off + symtab_size; off += 24 {
		name_off := read_u32(bytes, off)
		if name_off <= 0 || name_off >= strtab_size {
			continue
		}
		sym_name, ok := read_cstring(bytes, strtab_off + name_off)
		if !ok {
			continue
		}
		for req, idx in required {
			if sym_name == req {
				seen[idx] = true
			}
		}
	}
	for req, idx in required {
		if !seen[idx] {
			fmt.eprintfln("formula: selfhost stage2 .symtab is missing symbol %q", req)
			return false
		}
	}
	return true
}

// Three-stage self-hosting bootstrap verification:
//   Stage 0 (C compiler: clang & chibicc) -> build/selfhost/stage1 (byte-identical)
//   Stage 1 (stage1)                      -> build/selfhost/stage2
//   Stage 2 (stage2)                      -> build/selfhost/stage3
// Asserts `stage2 == stage3` byte-for-byte, validates stage2 ELF64 symbols,
// compiles & executes positive tests (arithmetic, features, stdlib BLAKE3,
// multi-module imports), and verifies negative error diagnostics.
selfhost_test :: proc() -> bool {
	if !os.exists(compiler_path_for("clang")) {
		sources := sources_collect() or_return
		compiler_build(.Clang, false, sources) or_return
	}
	when ODIN_OS != .Windows {
		if !os.exists(compiler_path_for("chibicc")) {
			sources := sources_collect() or_return
			compiler_build(.Chibicc, false, sources) or_return
		}
	}

	if err := os.make_directory_all("build/selfhost/tests"); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create build/selfhost/tests: %v", err)
		return false
	}

	when ODIN_OS == .Windows {
		// Cross-compile stage1 ELF64 on Windows and validate its ELF64 header/symbols.
		state, output := command_to_file({compiler_path_for("clang"), "--out", "build/selfhost", "build", "selfhost/build.fm"}, "build/selfhost/stage1-clang.log") or_return
		if state.exit_code != 0 {
			fmt.eprintfln("formula: Stage 0 build of selfhost/build.fm failed:\n%s", string(output))
			return false
		}
		s1_bytes, s1_err := os.read_entire_file("build/selfhost/stage1", context.allocator)
		if s1_err != nil || len(s1_bytes) < 64 || s1_bytes[0] != 0x7F || s1_bytes[1] != 'E' || s1_bytes[2] != 'L' || s1_bytes[3] != 'F' {
			fmt.eprintln("formula: selfhost stage1 cross-compiled on Windows is missing or invalid ELF64")
			return false
		}
		fmt.printfln("selfhost: stage1 cross-compiled cleanly on Windows (%d bytes, sha256=%s)", len(s1_bytes), sha256_hex(s1_bytes))
		return true
	} else {
		// 1. Stage 0 -> Stage 1 with BOTH clang and chibicc; assert byte equality.
		stage1_files: [Compiler][]byte
		for compiler in Compiler {
			name := COMPILER_NAMES[compiler]
			folder := fmt.tprintf("build/selfhost/%s", name)
			state, output := command_to_file({compiler_path_for(name), "--out", folder, "build", "selfhost/build.fm"}, fmt.tprintf("build/selfhost/stage1-%s.log", name)) or_return
			if state.exit_code != 0 {
				fmt.eprintfln("formula: Stage 0 (%s) build of selfhost/build.fm failed:\n%s", name, string(output))
				return false
			}
			bytes, err := os.read_entire_file(fmt.tprintf("%s/stage1", folder), context.allocator)
			if err != nil {
				fmt.eprintfln("formula: Stage 0 (%s) wrote no stage1: %v", name, err)
				return false
			}
			stage1_files[compiler] = bytes
		}
		if string(stage1_files[.Clang]) != string(stage1_files[.Chibicc]) {
			fmt.eprintln("formula: selfhost stage1 outputs from clang and chibicc differ")
			return false
		}

		// 2. Stage 1 -> Stage 2.
		t1 := time.now()
		s2_state, s2_out := command_to_file({"build/selfhost/clang/stage1", "build", "selfhost/driver", "-o", "build/selfhost/stage2"}, "build/selfhost/stage2.log") or_return
		d_s1_s2 := time.duration_milliseconds(time.since(t1))
		if s2_state.exit_code != 0 {
			fmt.eprintfln("formula: Stage 1 -> Stage 2 failed (exit %d):\n%s", s2_state.exit_code, string(s2_out))
			return false
		}

		// 3. Stage 2 -> Stage 3.
		t2 := time.now()
		s3_state, s3_out := command_to_file({"build/selfhost/stage2", "build", "selfhost/driver", "-o", "build/selfhost/stage3"}, "build/selfhost/stage3.log") or_return
		d_s2_s3 := time.duration_milliseconds(time.since(t2))
		if s3_state.exit_code != 0 {
			fmt.eprintfln("formula: Stage 2 -> Stage 3 failed (exit %d):\n%s", s3_state.exit_code, string(s3_out))
			return false
		}

		// 4. Cryptographic byte-for-byte fixed point check: stage2 == stage3!
		s2_bytes, s2_err := os.read_entire_file("build/selfhost/stage2", context.allocator)
		s3_bytes, s3_err := os.read_entire_file("build/selfhost/stage3", context.allocator)
		if s2_err != nil || s3_err != nil {
			fmt.eprintln("formula: failed to read build/selfhost/stage2 or stage3")
			return false
		}
		if string(s2_bytes) != string(s3_bytes) {
			fmt.eprintfln("formula: selfhost fixed point FAILED! stage2 (%dB, %s) != stage3 (%dB, %s)",
				len(s2_bytes), sha256_hex(s2_bytes), len(s3_bytes), sha256_hex(s3_bytes))
			return false
		}
		selfhost_elf_symbols_check(s2_bytes) or_return

		// 5. Positive execution battery compiled & run with stage2!
		Positive_Test :: struct {
			name:            string,
			source:          string,
			expected_stdout: string,
		}
		positives := [15]Positive_Test{
			{"arithmetic", "selfhost/tests/arithmetic.fm", ""},
			{"features", "selfhost/tests/features.fm", ""},
			{"stdlib_blake3", "selfhost/tests/stdlib_blake3.fm", "selfhost blake3 ok (crc=0xCBF43926)\n"},
			{"multi", "selfhost/tests/multi/main.fm", ""},
			{"floats", "selfhost/tests/floats.fm", ""},
			{"unions_bitsets_distinct", "selfhost/tests/unions_bitsets_distinct.fm", ""},
			{"polymorphism", "selfhost/tests/polymorphism.fm", ""},
			{"optimize", "selfhost/tests/optimize.fm", ""},
			{"defer_wave2", "selfhost/tests/defer_wave2.fm", ""},
			{"or_forms", "selfhost/tests/or_forms.fm", ""},
			{"comptime_run_assert", "selfhost/tests/comptime_run_assert.fm", ""},
			{"simd_sse2", "selfhost/tests/simd_sse2.fm", ""},
			{"proc_groups_named_args", "selfhost/tests/proc_groups_named_args.fm", ""},
			{"intrinsics_wave3", "selfhost/tests/intrinsics_wave3.fm", ""},
			{"stdlib_modern", "selfhost/tests/stdlib_modern.fm", ""},
		}
		for pt in positives {
			out_bin := fmt.tprintf("build/selfhost/tests/%s", pt.name)
			b_state, b_out := command_to_file({"build/selfhost/stage2", "build", pt.source, "-o", out_bin}, fmt.tprintf("build/selfhost/tests/%s-build.log", pt.name)) or_return
			if b_state.exit_code != 0 {
				fmt.eprintfln("formula: stage2 failed to compile %s:\n%s", pt.source, string(b_out))
				return false
			}
			r_state, r_out := command_to_file({out_bin}, fmt.tprintf("build/selfhost/tests/%s-run.log", pt.name)) or_return
			if r_state.exit_code != 0 || string(r_out) != pt.expected_stdout {
				fmt.eprintfln("formula: stage2 binary %s gave exit=%d stdout=%q (expected exit=0 stdout=%q)",
					out_bin, r_state.exit_code, string(r_out), pt.expected_stdout)
				return false
			}
		}

		// 6. Negative error tests: stage2 must reject invalid code with non-zero exit & diagnostics.
		negatives := [20]string{
			"selfhost/tests/error_undeclared.fm",
			"selfhost/tests/error_assert.fm",
			"selfhost/tests/error_arity.fm",
			"selfhost/tests/error_distinct.fm",
			"selfhost/tests/error_union_variant.fm",
			"selfhost/tests/error_poly_recursion.fm",
			"selfhost/tests/error_poly_proc_recursion.fm",
			"selfhost/tests/error_or_return_mismatch.fm",
			"selfhost/tests/error_or_break_outside_loop.fm",
			"selfhost/tests/error_run_impure.fm",
			"selfhost/tests/error_run_assert_fail.fm",
			"selfhost/tests/error_simd_mismatch.fm",
			"selfhost/tests/error_simd_invalid_lanes.fm",
			"selfhost/tests/error_simd_float_bitwise.fm",
			"selfhost/tests/error_proc_group_ambiguous.fm",
			"selfhost/tests/error_proc_group_no_match.fm",
			"selfhost/tests/error_named_arg_unknown.fm",
			"selfhost/tests/error_missing_required_param.fm",
			"selfhost/tests/error_named_arg_duplicate.fm",
			"selfhost/tests/error_positional_after_named.fm",
		}
		for neg in negatives {
			n_state, n_out := command_to_file({"build/selfhost/stage2", "check", neg}, "build/selfhost/tests/neg.log") or_return
			if n_state.exit_code == 0 || !strings.contains(string(n_out), "error:") {
				fmt.eprintfln("formula: stage2 must reject %s with error diagnostic, got exit=%d output=%q",
					neg, n_state.exit_code, string(n_out))
				return false
			}
		}

		fmt.printfln("selfhost: FIXED POINT VERIFIED (stage2 == stage3, %d bytes, sha256=%s)", len(s2_bytes), sha256_hex(s2_bytes))
		fmt.printfln("selfhost: stage1=%dB (clang==chibicc), stage1->stage2=%.1fms, stage2->stage3=%.1fms, %d positive + %d negative tests passed",
			len(stage1_files[.Clang]), d_s1_s2, d_s2_s3, len(positives), len(negatives))
		return true
	}
}
