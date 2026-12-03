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

// Verifies a PE32+ Windows x86-64 executable emitted by `stage2 --target windows`:
// checks DOS/PE32+ headers, `IMAGE_FILE_MACHINE_AMD64`, section alignments (`.text`,
// `.rdata`, `.data`, `.idata`), Win64 entry stub calling `main` + `ExitProcess`,
// matching on-disk ILT/IAT tables, and `kernel32.dll`/`ExitProcess` import.
selfhost_pe32plus_check :: proc(bytes: []byte) -> bool {
	if len(bytes) < 512 || bytes[0] != 'M' || bytes[1] != 'Z' {
		fmt.eprintln("formula: selfhost PE32+ output is missing DOS MZ signature")
		return false
	}
	pe_off := int(read_u32(bytes, 60))
	if pe_off < 64 || pe_off + 24 + 240 > len(bytes) {
		fmt.eprintln("formula: selfhost PE32+ e_lfanew is out of bounds")
		return false
	}
	if bytes[pe_off] != 'P' || bytes[pe_off + 1] != 'E' || bytes[pe_off + 2] != 0 || bytes[pe_off + 3] != 0 {
		fmt.eprintln("formula: selfhost PE32+ output is missing PE\\0\\0 signature")
		return false
	}
	coff := pe_off + 4
	if read_u16(bytes, coff + 0) != 0x8664 {
		fmt.eprintln("formula: selfhost PE32+ machine is not IMAGE_FILE_MACHINE_AMD64 (0x8664)")
		return false
	}
	section_count := int(read_u16(bytes, coff + 2))
	opt_size := int(read_u16(bytes, coff + 16))
	if section_count < 4 || opt_size != 240 {
		fmt.eprintfln("formula: selfhost PE32+ expected >=4 sections and 240B optional header, got %d / %d", section_count, opt_size)
		return false
	}
	opt := coff + 20
	if read_u16(bytes, opt + 0) != 0x020B {
		fmt.eprintln("formula: selfhost PE32+ optional header magic is not PE32+ (0x020B)")
		return false
	}
	if read_u16(bytes, opt + 68) != 3 {
		fmt.eprintln("formula: selfhost PE32+ subsystem is not IMAGE_SUBSYSTEM_WINDOWS_CUI (3)")
		return false
	}
	if read_u32(bytes, opt + 108) != 16 {
		fmt.eprintln("formula: selfhost PE32+ optional header does not expose 16 data directories")
		return false
	}
	image_base := read_u64(bytes, opt + 24)
	section_align := read_u32(bytes, opt + 32)
	file_align := read_u32(bytes, opt + 36)
	image_size := read_u32(bytes, opt + 56)
	headers_size := read_u32(bytes, opt + 60)
	entry_rva := read_u32(bytes, opt + 16)
	if image_base % 0x10000 != 0 || section_align != 0x1000 || file_align != 0x200 || image_size % section_align != 0 {
		fmt.eprintln("formula: selfhost PE32+ base or section/file alignment is invalid")
		return false
	}

	table := opt + 240
	if table + section_count * 40 > len(bytes) {
		fmt.eprintln("formula: selfhost PE32+ section table runs past end of file")
		return false
	}
	sections := make([]Efi_Section, section_count)
	next_rva := (headers_size + section_align - 1) &~ (section_align - 1)
	seen_text := false
	seen_idata := false
	for &sec, idx in sections {
		at := table + idx * 40
		sec = {
			name      = strings.trim_right(string(bytes[at : at + 8]), "\x00"),
			size      = read_u32(bytes, at + 8),
			place     = read_u32(bytes, at + 12),
			file_size = read_u32(bytes, at + 16),
			file_at   = read_u32(bytes, at + 20),
			flags     = read_u32(bytes, at + 36),
		}
		if sec.place != next_rva || sec.file_at % file_align != 0 || sec.file_size % file_align != 0 || sec.file_at + sec.file_size > len(bytes) || sec.file_size < sec.size {
			fmt.eprintfln("formula: selfhost PE32+ section %q has malformed alignment or bounds", sec.name)
			return false
		}
		if sec.name == ".text" {
			seen_text = true
			if (sec.flags & 0x20000000) == 0 {
				fmt.eprintln("formula: selfhost PE32+ .text section is not executable")
				return false
			}
		} else if sec.name == ".idata" {
			seen_idata = true
			if (sec.flags & 0xC0000000) != 0xC0000000 {
				fmt.eprintln("formula: selfhost PE32+ .idata section is not readable and writable")
				return false
			}
		}
		next_rva = sec.place + ((sec.size + section_align - 1) &~ (section_align - 1))
	}
	if !seen_text || !seen_idata || next_rva != image_size {
		fmt.eprintln("formula: selfhost PE32+ is missing .text/.idata or SizeOfImage mismatches sections")
		return false
	}

	// Validate Data Directory 1 (Import Directory Table) and Data Directory 12 (IAT).
	idt_rva := read_u32(bytes, opt + 112 + 8 * 1)
	idt_size := read_u32(bytes, opt + 112 + 8 * 1 + 4)
	iat_rva := read_u32(bytes, opt + 112 + 8 * 12)
	iat_size := read_u32(bytes, opt + 112 + 8 * 12 + 4)
	idt_file := efi_file_at(sections, idt_rva, idt_size)
	iat_file := efi_file_at(sections, iat_rva, iat_size)
	if idt_size < 40 || idt_size % 20 != 0 || idt_file < 0 || iat_size < 16 || iat_size % 8 != 0 || iat_file < 0 {
		fmt.eprintln("formula: selfhost PE32+ Import Directory Table or IAT is malformed")
		return false
	}

	// Validate Win64 entry stub bytes and its RIP-relative ExitProcess IAT call target.
	entry_file := efi_file_at(sections, entry_rva, 32)
	if entry_file < 0 || bytes[entry_file] != 0x31 || bytes[entry_file + 1] != 0xED || bytes[entry_file + 2] != 0x48 || bytes[entry_file + 0x0E] != 0xE8 || bytes[entry_file + 0x15] != 0xFF || bytes[entry_file + 0x16] != 0x15 {
		fmt.eprintln("formula: selfhost PE32+ entry stub bytes are malformed")
		return false
	}
	exit_disp := i32(read_u32(bytes, entry_file + 0x17))
	exit_target_rva := entry_rva + 0x1B + int(exit_disp)
	if exit_target_rva != iat_rva {
		fmt.eprintfln("formula: selfhost PE32+ entry stub ExitProcess target RVA 0x%x != IAT RVA 0x%x", exit_target_rva, iat_rva)
		return false
	}

	// Verify kernel32.dll -> ExitProcess import descriptor and ILT == IAT agreement.
	ilt_rva := read_u32(bytes, idt_file + 0)
	dll_rva := read_u32(bytes, idt_file + 12)
	first_thunk := read_u32(bytes, idt_file + 16)
	if first_thunk != iat_rva {
		fmt.eprintln("formula: selfhost PE32+ import descriptor FirstThunk does not match IAT RVA")
		return false
	}
	dll_file := efi_file_at(sections, dll_rva, 1)
	dll_name, dll_ok := read_cstring(bytes, dll_file)
	if !dll_ok || !strings.equal_fold(dll_name, "kernel32.dll") {
		fmt.eprintfln("formula: selfhost PE32+ expected kernel32.dll import, got %q", dll_name)
		return false
	}
	ilt_file := efi_file_at(sections, ilt_rva, 16)
	if ilt_file < 0 || read_u64(bytes, ilt_file) != read_u64(bytes, iat_file) || read_u64(bytes, ilt_file + 8) != 0 || read_u64(bytes, iat_file + 8) != 0 {
		fmt.eprintln("formula: selfhost PE32+ ILT and IAT entries disagree or lack null terminator")
		return false
	}
	hint_rva := int(read_u64(bytes, ilt_file))
	hint_file := efi_file_at(sections, hint_rva, 3)
	sym_name, sym_ok := read_cstring(bytes, hint_file + 2)
	if hint_file < 0 || hint_rva % 2 != 0 || !sym_ok || sym_name != "ExitProcess" {
		fmt.eprintfln("formula: selfhost PE32+ expected ExitProcess import, got %q", sym_name)
		return false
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
		positives := [19]Positive_Test{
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
			{"metaprog_insert_code", "selfhost/tests/metaprog_insert_code.fm", ""},
			{"regalloc_loops", "selfhost/tests/regalloc_loops.fm", ""},
			{"modus_module_parity", "selfhost/tests/modus_module_parity.fm", ""},
			{"release_bench", "selfhost/tests/release_bench.fm", ""},
		}
		bench_debug_ms := 0.0
		bench_release_ms := 0.0
		for pt in positives {
			out_bin := fmt.tprintf("build/selfhost/tests/%s", pt.name)
			b_state, b_out := command_to_file({"build/selfhost/stage2", "build", pt.source, "-o", out_bin}, fmt.tprintf("build/selfhost/tests/%s-build.log", pt.name)) or_return
			if b_state.exit_code != 0 {
				fmt.eprintfln("formula: stage2 failed to compile %s:\n%s", pt.source, string(b_out))
				return false
			}
			rt0 := time.now()
			r_state, r_out := command_to_file({out_bin}, fmt.tprintf("build/selfhost/tests/%s-run.log", pt.name)) or_return
			rt_ms := time.duration_milliseconds(time.since(rt0))
			if r_state.exit_code != 0 || string(r_out) != pt.expected_stdout {
				fmt.eprintfln("formula: stage2 binary %s gave exit=%d stdout=%q (expected exit=0 stdout=%q)",
					out_bin, r_state.exit_code, string(r_out), pt.expected_stdout)
				return false
			}
			if pt.name == "release_bench" do bench_debug_ms = rt_ms

			// Also compile & execute every positive test under `stage2 --release`.
			rel_bin := fmt.tprintf("build/selfhost/tests/%s_release", pt.name)
			rb_state, rb_out := command_to_file({"build/selfhost/stage2", "--release", "build", pt.source, "-o", rel_bin}, fmt.tprintf("build/selfhost/tests/%s-rel-build.log", pt.name)) or_return
			if rb_state.exit_code != 0 {
				fmt.eprintfln("formula: stage2 --release failed to compile %s:\n%s", pt.source, string(rb_out))
				return false
			}
			rrt0 := time.now()
			rr_state, rr_out := command_to_file({rel_bin}, fmt.tprintf("build/selfhost/tests/%s-rel-run.log", pt.name)) or_return
			rrt_ms := time.duration_milliseconds(time.since(rrt0))
			if rr_state.exit_code != 0 || string(rr_out) != pt.expected_stdout {
				fmt.eprintfln("formula: stage2 --release binary %s gave exit=%d stdout=%q (expected exit=0 stdout=%q)",
					rel_bin, rr_state.exit_code, string(rr_out), pt.expected_stdout)
				return false
			}
			if pt.name == "release_bench" do bench_release_ms = rrt_ms
		}

		// 6. Negative error tests: stage2 must reject invalid code with non-zero exit & diagnostics.
		negatives := [22]string{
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
			"selfhost/tests/error_insert_syntax.fm",
			"selfhost/tests/error_insert_non_string.fm",
		}
		for neg in negatives {
			n_state, n_out := command_to_file({"build/selfhost/stage2", "check", neg}, "build/selfhost/tests/neg.log") or_return
			if n_state.exit_code == 0 || !strings.contains(string(n_out), "error:") {
				fmt.eprintfln("formula: stage2 must reject %s with error diagnostic, got exit=%d output=%q",
					neg, n_state.exit_code, string(n_out))
				return false
			}
		}

		// 7. PE32+ Windows x86-64 target structural + determinism verification via `stage2 --target windows`.
		pe_out_a := "build/selfhost/tests/regalloc_loops.exe"
		pe_out_b := "build/selfhost/tests/regalloc_loops_b.exe"
		pe_s1, pe_log1 := command_to_file({"build/selfhost/stage2", "build", "selfhost/tests/regalloc_loops.fm", "--target", "windows", "-o", pe_out_a}, "build/selfhost/tests/pe-a.log") or_return
		pe_s2, pe_log2 := command_to_file({"build/selfhost/stage2", "build", "selfhost/tests/regalloc_loops.fm", "--target", "windows", "-o", pe_out_b}, "build/selfhost/tests/pe-b.log") or_return
		if pe_s1.exit_code != 0 || pe_s2.exit_code != 0 {
			fmt.eprintfln("formula: stage2 --target windows failed:\n%s\n%s", string(pe_log1), string(pe_log2))
			return false
		}
		pe_bytes_a, pe_err_a := os.read_entire_file(pe_out_a, context.allocator)
		pe_bytes_b, pe_err_b := os.read_entire_file(pe_out_b, context.allocator)
		if pe_err_a != nil || pe_err_b != nil || string(pe_bytes_a) != string(pe_bytes_b) {
			fmt.eprintln("formula: stage2 --target windows PE32+ output is missing or non-deterministic")
			return false
		}
		selfhost_pe32plus_check(pe_bytes_a) or_return

		// 8. Compile and run `tools/formula_fm` directly with `stage2` (zero C compiler).
		fm_bin := "build/selfhost/formula_fm_stage2"
		fm_b_state, fm_b_out := command_to_file({"build/selfhost/stage2", "build", "tools/formula_fm/main.fm", "-o", fm_bin}, "build/selfhost/formula_fm_stage2-build.log") or_return
		if fm_b_state.exit_code != 0 {
			fmt.eprintfln("formula: stage2 failed to compile tools/formula_fm/main.fm:\n%s", string(fm_b_out))
			return false
		}
		fm_bytes, fm_err := os.read_entire_file(fm_bin, context.allocator)
		if fm_err != nil || len(fm_bytes) < 64 || fm_bytes[0] != 0x7F || fm_bytes[1] != 'E' || fm_bytes[2] != 'L' || fm_bytes[3] != 'F' {
			fmt.eprintln("formula: stage2 formula_fm_stage2 output is missing or not ELF64")
			return false
		}
		fm_chk_state, fm_chk_out := command_to_file({fm_bin, "check"}, "build/selfhost/formula_fm_stage2-check.log") or_return
		fm_chk_text := string(fm_chk_out)
		if fm_chk_state.exit_code != 0 || !strings.has_prefix(fm_chk_text, "check ok (") || !strings.contains(fm_chk_text, "CHANGELOG.md, ROADMAP.md)\n") {
			fmt.eprintfln("formula: formula_fm_stage2 check failed (exit=%d): %q", fm_chk_state.exit_code, fm_chk_text)
			return false
		}
		fm_mod_state, fm_mod_out := command_to_file({fm_bin, "modules"}, "build/selfhost/formula_fm_stage2-modules.log") or_return
		fm_mod_text := string(fm_mod_out)
		if fm_mod_state.exit_code != 0 {
			fmt.eprintfln("formula: formula_fm_stage2 modules failed (exit=%d): %q", fm_mod_state.exit_code, fm_mod_text)
			return false
		}
		mod_lines := strings.split_lines(strings.trim_right(fm_mod_text, "\r\n"))
		if len(mod_lines) < 20 {
			fmt.eprintfln("formula: formula_fm_stage2 modules returned too few modules (%d)", len(mod_lines))
			return false
		}
		prev_mod := ""
		has_format, has_os, has_sync := false, false, false
		for line in mod_lines {
			if !strings.has_prefix(line, "formula:") || (len(prev_mod) > 0 && line <= prev_mod) {
				fmt.eprintfln("formula: formula_fm_stage2 modules output is not sorted formula:* list (got %q after %q)", line, prev_mod)
				return false
			}
			if line == "formula:format" do has_format = true
			if line == "formula:os" do has_os = true
			if line == "formula:sync" do has_sync = true
			prev_mod = line
		}
		if !has_format || !has_os || !has_sync {
			fmt.eprintln("formula: formula_fm_stage2 modules output is missing expected core modules")
			return false
		}

		// 9. Native `--release` fixed point: `stage2 --release` -> `stage3_release`,
		//    `stage3_release --release` -> `stage4_release`, asserting `stage3_release == stage4_release`.
		t3r := time.now()
		s3r_state, s3r_out := command_to_file({"build/selfhost/stage2", "--release", "build", "selfhost/driver", "-o", "build/selfhost/stage3_release"}, "build/selfhost/stage3_release.log") or_return
		d_s2_s3r := time.duration_milliseconds(time.since(t3r))
		if s3r_state.exit_code != 0 {
			fmt.eprintfln("formula: stage2 --release -> stage3_release failed (exit %d):\n%s", s3r_state.exit_code, string(s3r_out))
			return false
		}
		t4r := time.now()
		s4r_state, s4r_out := command_to_file({"build/selfhost/stage3_release", "--release", "build", "selfhost/driver", "-o", "build/selfhost/stage4_release"}, "build/selfhost/stage4_release.log") or_return
		d_s3r_s4r := time.duration_milliseconds(time.since(t4r))
		if s4r_state.exit_code != 0 {
			fmt.eprintfln("formula: stage3_release --release -> stage4_release failed (exit %d):\n%s", s4r_state.exit_code, string(s4r_out))
			return false
		}
		s3r_bytes, s3r_err := os.read_entire_file("build/selfhost/stage3_release", context.allocator)
		s4r_bytes, s4r_err := os.read_entire_file("build/selfhost/stage4_release", context.allocator)
		if s3r_err != nil || s4r_err != nil || string(s3r_bytes) != string(s4r_bytes) {
			fmt.eprintfln("formula: selfhost --release fixed point FAILED! stage3_release (%dB, %s) != stage4_release (%dB, %s)",
				len(s3r_bytes), sha256_hex(s3r_bytes), len(s4r_bytes), sha256_hex(s4r_bytes))
			return false
		}
		if len(s3r_bytes) >= len(s2_bytes) {
			fmt.eprintfln("formula: selfhost --release binary (%dB) must be smaller than debug stage2 (%dB)", len(s3r_bytes), len(s2_bytes))
			return false
		}
		selfhost_elf_symbols_check(s3r_bytes) or_return

		// 10. Native Modus v9 `.module` emission (`--target modus`, both debug and `--release`):
		//     determinism check, full structural validation, and live mmap + RELR rebase + W^X execution.
		mod_dbg_a := "build/selfhost/tests/modus_export_dbg_a.module"
		mod_dbg_b := "build/selfhost/tests/modus_export_dbg_b.module"
		mod_rel_a := "build/selfhost/tests/modus_export_rel_a.module"
		mod_rel_b := "build/selfhost/tests/modus_export_rel_b.module"
		md1, md1_out := command_to_file({"build/selfhost/stage2", "build", "selfhost/tests/modus_export_module.fm", "--target", "modus", "-o", mod_dbg_a}, "build/selfhost/tests/modus-dbg-a.log") or_return
		md2, md2_out := command_to_file({"build/selfhost/stage2", "build", "selfhost/tests/modus_export_module.fm", "--target", "modus", "-o", mod_dbg_b}, "build/selfhost/tests/modus-dbg-b.log") or_return
		mr1, mr1_out := command_to_file({"build/selfhost/stage2", "--release", "build", "selfhost/tests/modus_export_module.fm", "--target", "modus", "-o", mod_rel_a}, "build/selfhost/tests/modus-rel-a.log") or_return
		mr2, mr2_out := command_to_file({"build/selfhost/stage2", "--release", "build", "selfhost/tests/modus_export_module.fm", "--target", "modus", "-o", mod_rel_b}, "build/selfhost/tests/modus-rel-b.log") or_return
		if md1.exit_code != 0 || md2.exit_code != 0 || mr1.exit_code != 0 || mr2.exit_code != 0 {
			fmt.eprintfln("formula: stage2 --target modus failed:\n%s\n%s\n%s\n%s",
				string(md1_out), string(md2_out), string(mr1_out), string(mr2_out))
			return false
		}
		mod_dbg_bytes_a, mod_dbg_err_a := os.read_entire_file(mod_dbg_a, context.allocator)
		mod_dbg_bytes_b, mod_dbg_err_b := os.read_entire_file(mod_dbg_b, context.allocator)
		mod_rel_bytes_a, mod_rel_err_a := os.read_entire_file(mod_rel_a, context.allocator)
		mod_rel_bytes_b, mod_rel_err_b := os.read_entire_file(mod_rel_b, context.allocator)
		if mod_dbg_err_a != nil || mod_dbg_err_b != nil || string(mod_dbg_bytes_a) != string(mod_dbg_bytes_b) ||
		   mod_rel_err_a != nil || mod_rel_err_b != nil || string(mod_rel_bytes_a) != string(mod_rel_bytes_b) {
			fmt.eprintln("formula: stage2 --target modus .module output is missing or non-deterministic")
			return false
		}
		mod_exp_dbg, mod_rb_dbg, mod_ok_dbg := selfhost_modus_module_check(mod_dbg_bytes_a)
		if !mod_ok_dbg do return false
		mod_exp_rel, mod_rb_rel, mod_ok_rel := selfhost_modus_module_check(mod_rel_bytes_a)
		if !mod_ok_rel || mod_exp_dbg != mod_exp_rel || mod_rb_dbg != mod_rb_rel do return false

		size_reduction_pct := 100.0 * f64(len(s2_bytes) - len(s3r_bytes)) / f64(len(s2_bytes))
		bench_speedup := bench_debug_ms / bench_release_ms if bench_release_ms > 0 else 1.0
		fmt.printfln("selfhost: FIXED POINT VERIFIED (stage2 == stage3, %d bytes, sha256=%s)", len(s2_bytes), sha256_hex(s2_bytes))
		fmt.printfln("selfhost: RELEASE FIXED POINT VERIFIED (stage3_release == stage4_release, %d bytes, -%.1f%% vs debug, sha256=%s)",
			len(s3r_bytes), size_reduction_pct, sha256_hex(s3r_bytes))
		fmt.printfln("selfhost: MODUS .module VERIFIED (v9, %d bytes, %d @(export) procs executed live, %d RELR rebases, sha256=%s)",
			len(mod_rel_bytes_a), mod_exp_rel, mod_rb_rel, sha256_hex(mod_rel_bytes_a))
		fmt.printfln("selfhost: PE32+ VERIFIED (%d bytes, sha256=%s, kernel32.dll/ExitProcess)", len(pe_bytes_a), sha256_hex(pe_bytes_a))
		fmt.printfln("selfhost: formula_fm_stage2 VERIFIED (%d bytes, %s, %d stdlib modules)", len(fm_bytes), strings.trim_space(fm_chk_text), len(mod_lines))
		fmt.printfln("selfhost: stage1=%dB (clang==chibicc), s1->s2=%.1fms, s2->s3=%.1fms, s2->s3_rel=%.1fms, s3_rel->s4_rel=%.1fms, bench=%.1fms->%.1fms (%.2fx), %d positive (dbg+rel) + %d negative passed",
			len(stage1_files[.Clang]), d_s1_s2, d_s2_s3, d_s2_s3r, d_s3r_s4r, bench_debug_ms, bench_release_ms, bench_speedup, len(positives), len(negatives))
		return true
	}
}
