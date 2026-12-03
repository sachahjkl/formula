package formula_tool

import "core:fmt"
import "core:os"
import "core:strings"

// The EFI application of examples/efi_hello: the two compilers write the same
// bytes, and its headers read back as an EFI application of x86-64 whose
// base relocations each point at an address of the image. No firmware runs
// here: efi-run, an opt-in command, runs it in QEMU.
efi_test :: proc() -> bool {
	files: [Compiler][]byte
	clang_formula := compiler_path_for("clang")
	when ODIN_OS == .Windows {
		state, output := command_to_file({clang_formula, "--out", "build/examples/clang", "build", "examples/efi_hello/build.fm"}, "build/clang/build-output") or_return
		if state.exit_code != 0 {
			fmt.eprintfln("formula: the build of examples/efi_hello by clang failed:\n%s", string(output))
			return false
		}
		bytes, read_error := os.read_entire_file("build/examples/clang/hello.efi", context.allocator)
		if read_error != nil {
			fmt.eprintfln("formula: the build of examples/efi_hello wrote no hello.efi: %v", read_error)
			return false
		}
		files[.Clang] = bytes
	} else {
		for compiler in Compiler {
			name := COMPILER_NAMES[compiler]
			folder := fmt.tprintf("build/examples/%s", name)
			state, output := command_to_file({compiler_path_for(name), "--out", folder, "build", "examples/efi_hello/build.fm"}, fmt.tprintf("build/%s/build-output", name)) or_return
			if state.exit_code != 0 {
				fmt.eprintfln("formula: the build of examples/efi_hello by %s failed:\n%s", name, string(output))
				return false
			}
			path := fmt.tprintf("%s/hello.efi", folder)
			bytes, read_error := os.read_entire_file(path, context.allocator)
			if read_error != nil {
				fmt.eprintfln("formula: the build of examples/efi_hello wrote no %s: %v", path, read_error)
				return false
			}
			files[compiler] = bytes
		}
		if string(files[.Clang]) != string(files[.Chibicc]) {
			fmt.eprintln("formula: the outputs hello.efi of examples/efi_hello from clang and chibicc differ")
			return false
		}
	}
	release_state, release_output := command_to_file({clang_formula, "--release", "--out", "build/examples/release", "build", "examples/efi_hello/build.fm"}, "build/clang/build-output") or_return
	if release_state.exit_code != 0 {
		fmt.eprintfln("formula: the release build of examples/efi_hello failed:\n%s", string(release_output))
		return false
	}
	release, release_error := os.read_entire_file("build/examples/release/hello.efi", context.allocator)
	if release_error != nil {
		fmt.eprintfln("formula: the release build of examples/efi_hello wrote no hello.efi: %v", release_error)
		return false
	}
	efi_headers_check(files[.Clang], "examples/efi_hello/hello.efi") or_return
	efi_headers_check(release, "examples/efi_hello/hello.efi of the release mode") or_return
	windows_pe_test() or_return
	visualiser_test() or_return
	stdlib_os_test() or_return
	selfhost_test() or_return
	self_tool() or_return
	when ODIN_OS == .Windows {
		return true
	} else {
		raylib_poc_test() or_return
		modus_boot_test() or_return
		return modus_host_tests()
	}
}

// Reads a NUL-terminated ASCII string from `bytes` starting at `at`, bounded by `limit`.
read_cstring :: proc(bytes: []byte, at: int) -> (text: string, ok: bool) {
	if at < 0 || at >= len(bytes) {
		return "", false
	}
	end := at
	for end < len(bytes) && bytes[end] != 0 {
		end += 1
	}
	if end >= len(bytes) {
		return "", false
	}
	return string(bytes[at:end]), true
}

// Cross-compiles examples/windows_system/build.fm with both clang and chibicc
// (and --release), checks byte-for-byte identity, and structurally validates
// PE32+ headers, subsystem, version fields, `.idata` (Data Directories 1 and
// 12), DLL imports, and base relocations.
windows_pe_test :: proc() -> bool {
	files: [Compiler][]byte
	clang_formula := compiler_path_for("clang")
	when ODIN_OS == .Windows {
		state, output := command_to_file({clang_formula, "--out", "build/examples/clang", "build", "examples/windows_system/build.fm"}, "build/clang/build-output") or_return
		if state.exit_code != 0 {
			fmt.eprintfln("formula: the build of examples/windows_system by clang failed:\n%s", string(output))
			return false
		}
		bytes, read_error := os.read_entire_file("build/examples/clang/windows_system.exe", context.allocator)
		if read_error != nil {
			fmt.eprintfln("formula: the build of examples/windows_system wrote no windows_system.exe: %v", read_error)
			return false
		}
		files[.Clang] = bytes
	} else {
		for compiler in Compiler {
			name := COMPILER_NAMES[compiler]
			folder := fmt.tprintf("build/examples/%s", name)
			state, output := command_to_file({compiler_path_for(name), "--out", folder, "build", "examples/windows_system/build.fm"}, fmt.tprintf("build/%s/build-output", name)) or_return
			if state.exit_code != 0 {
				fmt.eprintfln("formula: the build of examples/windows_system by %s failed:\n%s", name, string(output))
				return false
			}
			path := fmt.tprintf("%s/windows_system.exe", folder)
			bytes, read_error := os.read_entire_file(path, context.allocator)
			if read_error != nil {
				fmt.eprintfln("formula: the build of examples/windows_system wrote no %s: %v", path, read_error)
				return false
			}
			files[compiler] = bytes
		}
		if string(files[.Clang]) != string(files[.Chibicc]) {
			fmt.eprintln("formula: the outputs windows_system.exe of examples/windows_system from clang and chibicc differ")
			return false
		}
	}
	release_state, release_output := command_to_file({clang_formula, "--release", "--out", "build/examples/release", "build", "examples/windows_system/build.fm"}, "build/clang/build-output") or_return
	if release_state.exit_code != 0 {
		fmt.eprintfln("formula: the release build of examples/windows_system failed:\n%s", string(release_output))
		return false
	}
	release, release_error := os.read_entire_file("build/examples/release/windows_system.exe", context.allocator)
	if release_error != nil {
		fmt.eprintfln("formula: the release build of examples/windows_system wrote no windows_system.exe: %v", release_error)
		return false
	}
	windows_pe_headers_check(files[.Clang], "examples/windows_system/windows_system.exe") or_return
	windows_pe_headers_check(release, "examples/windows_system/windows_system.exe of the release mode") or_return
	when ODIN_OS == .Windows {
		for exe_path in ([2]string{"build/examples/clang/windows_system.exe", "build/examples/release/windows_system.exe"}) {
			run_state, run_output := command_to_file({exe_path}, "build/examples/windows-run-output") or_return
			if run_state.exit_code != 0 || string(run_output) != "windows imports ok\n" {
				fmt.eprintfln("formula: %s gave exit code %d and output %q", exe_path, run_state.exit_code, string(run_output))
				return false
			}
		}
	}
	return true
}

// Verifies `--impure` native `#run` and live compile-time `examples/visualiser`
// in headless mode (`HEADLESS=1`, `SLOW_MS=0` so zero GUI windows open):
// 1. Without `--impure`, `formula build examples/visualiser` must fail with
//    a diagnostic stating `--impure` is required.
// 2. With `--impure`, running `examples/visualiser` executes live inside `#run`
//    (both clang & chibicc on Linux, plus `--release`), driving `target/app.fm`
//    through `compiler.message_next`, `code_add`, and live recompile (`R`),
//    rendering 960x600 frames and writing `"visualiser live headless ok\n"`.
// 3. Targeting an external project via `--define TARGET=examples/hello/hello.fm`
//    also compiles and renders live inside `#run`.
visualiser_test :: proc() -> bool {
	clang_formula := compiler_path_for("clang")

	// 1. Sandbox boundary: pure build without --impure must fail.
	pure_state, pure_output := command_to_file({clang_formula, "build", "examples/visualiser"}, "build/clang/visualiser-pure-output") or_return
	if pure_state.exit_code == 0 || !strings.contains(string(pure_output), "requires --impure") {
		fmt.eprintfln("formula: pure build of examples/visualiser must fail with 'requires --impure', got exit %d:\n%s", pure_state.exit_code, string(pure_output))
		return false
	}

	// 2. Live --impure headless visualiser on default target/app.fm.
	when ODIN_OS == .Windows {
		state, output := command_to_file({clang_formula, "build", "--impure", "--define", "HEADLESS=1", "--define", "SLOW_MS=0", "examples/visualiser"}, "build/clang/visualiser-live-output") or_return
		if state.exit_code != 0 || string(output) != "visualiser live headless ok\n" {
			fmt.eprintfln("formula: live visualiser by clang gave exit %d and output %q", state.exit_code, string(output))
			return false
		}
	} else {
		for compiler in Compiler {
			name := COMPILER_NAMES[compiler]
			state, output := command_to_file({compiler_path_for(name), "build", "--impure", "--define", "HEADLESS=1", "--define", "SLOW_MS=0", "examples/visualiser"}, fmt.tprintf("build/%s/visualiser-live-output", name)) or_return
			if state.exit_code != 0 || string(output) != "visualiser live headless ok\n" {
				fmt.eprintfln("formula: live visualiser by %s gave exit %d and output %q", name, state.exit_code, string(output))
				return false
			}
		}
	}

	// 3. Live --impure headless visualiser in --release mode and with external TARGET.
	rel_state, rel_output := command_to_file({clang_formula, "--release", "build", "--impure", "--define", "HEADLESS=1", "--define", "SLOW_MS=0", "examples/visualiser"}, "build/clang/visualiser-release-output") or_return
	if rel_state.exit_code != 0 || string(rel_output) != "visualiser live headless ok\n" {
		fmt.eprintfln("formula: release live visualiser gave exit %d and output %q", rel_state.exit_code, string(rel_output))
		return false
	}
	ext_state, ext_output := command_to_file({clang_formula, "build", "--impure", "--define", "HEADLESS=1", "--define", "SLOW_MS=0", "--define", "TARGET=examples/hello/hello.fm", "examples/visualiser"}, "build/clang/visualiser-target-output") or_return
	if ext_state.exit_code != 0 || string(ext_output) != "visualiser live headless ok\n" {
		fmt.eprintfln("formula: live visualiser with external TARGET gave exit %d and output %q", ext_state.exit_code, string(ext_output))
		return false
	}
	return true
}

// Verifies the cross-platform `formula:os` standard library module live inside
// `--impure` `#run` on both Linux (clang + chibicc) and Windows (clang).
stdlib_os_test :: proc() -> bool {
	when ODIN_OS == .Windows {
		state, output := command_to_file({compiler_path_for("clang"), "build", "--impure", "examples/stdlib_os/build.fm"}, "build/clang/stdlib-os-output") or_return
		if state.exit_code != 0 || string(output) != "stdlib os smoke ok\n" {
			fmt.eprintfln("formula: stdlib_os smoke on Windows gave exit %d and output %q", state.exit_code, string(output))
			return false
		}
	} else {
		for compiler in Compiler {
			name := COMPILER_NAMES[compiler]
			state, output := command_to_file({compiler_path_for(name), "build", "--impure", "examples/stdlib_os/build.fm"}, fmt.tprintf("build/%s/stdlib-os-output", name)) or_return
			if state.exit_code != 0 || string(output) != "stdlib os smoke ok\n" {
				fmt.eprintfln("formula: stdlib_os smoke by %s gave exit %d and output %q", name, state.exit_code, string(output))
				return false
			}
		}
	}
	return true
}

// Reads the PT_INTERP dynamic linker path from `/proc/self/exe` so dynamic
// ELF tests execute on both standard Linux and NixOS.
host_elf_interpreter :: proc() -> (interpreter: string, ok: bool) {
	bytes, read_error := os.read_entire_file("/proc/self/exe", context.allocator)
	if read_error != nil || len(bytes) < 64 {
		return "", false
	}
	if bytes[0] != 0x7F || bytes[1] != 'E' || bytes[2] != 'L' || bytes[3] != 'F' || bytes[4] != 2 {
		return "", false
	}
	phoff := int(read_u64(bytes, 32))
	phentsize := read_u16(bytes, 54)
	phnum := read_u16(bytes, 56)
	if phoff < 0 || phentsize < 56 || phnum <= 0 || phoff + phentsize * phnum > len(bytes) {
		return "", false
	}
	for i in 0 ..< phnum {
		at := phoff + i * phentsize
		if read_u32(bytes, at) == 3 { // PT_INTERP
			offset := int(read_u64(bytes, at + 8))
			return read_cstring(bytes, offset)
		}
	}
	return "", false
}

// Validates the emitted dynamic ELF executable (`ET_EXEC`) and relocatable ELF
// object (`ET_REL`) of `examples/raylib_poc`, ensuring auto-discovered imports
// emit exactly 15 symbols and omit unused `CloseWindow`.
raylib_poc_elf_check :: proc(dyn_bytes: []byte, obj_bytes: []byte, label: string) -> bool {
	fail :: proc(label: string, fact: string) -> bool {
		fmt.eprintfln("formula: %s: %s", label, fact)
		return false
	}
	// Check dynamic ET_EXEC `.dynsym` count (1 + 15 = 16) and `.dynstr`.
	if len(dyn_bytes) < 64 || dyn_bytes[0] != 0x7F || dyn_bytes[1] != 'E' || dyn_bytes[2] != 'L' || dyn_bytes[3] != 'F' || read_u16(dyn_bytes, 16) != 2 {
		return fail(label, "dynamic output is not an ELF64 ET_EXEC")
	}
	dyn_shoff := int(read_u64(dyn_bytes, 40))
	dyn_shnum := read_u16(dyn_bytes, 60)
	if dyn_shoff <= 0 || dyn_shnum < 7 || dyn_shoff + dyn_shnum * 64 > len(dyn_bytes) {
		return fail(label, "dynamic output has malformed section headers")
	}
	dynsym_size := int(read_u64(dyn_bytes, dyn_shoff + 5 * 64 + 32))
	dynstr_off := int(read_u64(dyn_bytes, dyn_shoff + 6 * 64 + 24))
	dynstr_size := int(read_u64(dyn_bytes, dyn_shoff + 6 * 64 + 32))
	if dynsym_size != 16 * 24 {
		return fail(label, fmt.tprintf("expected 15 auto-discovered dynamic imports (16 .dynsym entries), got %d", dynsym_size / 24))
	}
	if dynstr_off < 0 || dynstr_off + dynstr_size > len(dyn_bytes) || strings.contains(string(dyn_bytes[dynstr_off:dynstr_off + dynstr_size]), "CloseWindow\x00") {
		return fail(label, "dynamic output imported unused symbol CloseWindow")
	}

	// Check relocatable ET_REL `.symtab` (15 SHN_UNDEF symbols, global `main`, no `CloseWindow`).
	if len(obj_bytes) < 64 || obj_bytes[0] != 0x7F || obj_bytes[1] != 'E' || obj_bytes[2] != 'L' || obj_bytes[3] != 'F' || read_u16(obj_bytes, 16) != 1 || read_u16(obj_bytes, 56) != 0 {
		return fail(label, "object output is not an ELF64 ET_REL")
	}
	obj_shoff := int(read_u64(obj_bytes, 40))
	obj_shnum := read_u16(obj_bytes, 60)
	obj_shstrndx := read_u16(obj_bytes, 62)
	if obj_shoff <= 0 || obj_shnum < 8 || obj_shstrndx >= obj_shnum || obj_shoff + obj_shnum * 64 > len(obj_bytes) {
		return fail(label, "object output has malformed section headers")
	}
	shstr_off := int(read_u64(obj_bytes, obj_shoff + obj_shstrndx * 64 + 24))
	shstr_size := int(read_u64(obj_bytes, obj_shoff + obj_shstrndx * 64 + 32))
	if shstr_off < 0 || shstr_off + shstr_size > len(obj_bytes) || !strings.contains(string(obj_bytes[shstr_off:shstr_off + shstr_size]), ".note.GNU-stack\x00") {
		return fail(label, "object output is missing .note.GNU-stack")
	}
	undef_count := 0
	seen_main := false
	for s in 0 ..< obj_shnum {
		hdr := obj_shoff + s * 64
		if read_u32(obj_bytes, hdr + 4) != 2 { // SHT_SYMTAB
			continue
		}
		sym_off := int(read_u64(obj_bytes, hdr + 24))
		sym_size := int(read_u64(obj_bytes, hdr + 32))
		str_idx := read_u32(obj_bytes, hdr + 40)
		first_global := read_u32(obj_bytes, hdr + 44)
		str_off := int(read_u64(obj_bytes, obj_shoff + str_idx * 64 + 24))
		str_size := int(read_u64(obj_bytes, obj_shoff + str_idx * 64 + 32))
		if sym_off < 0 || sym_off + sym_size > len(obj_bytes) || str_off < 0 || str_off + str_size > len(obj_bytes) {
			return fail(label, "object output has out-of-bounds .symtab/.strtab")
		}
		if strings.contains(string(obj_bytes[str_off:str_off + str_size]), "CloseWindow\x00") {
			return fail(label, "object output emitted unused symbol CloseWindow")
		}
		count := sym_size / 24
		for i in 1 ..< count {
			ent := sym_off + i * 24
			name_off := read_u32(obj_bytes, ent + 0)
			bind := obj_bytes[ent + 4] >> 4
			shndx := read_u16(obj_bytes, ent + 6)
			if i < first_global && bind != 0 {
				return fail(label, "non-local symbol before .symtab sh_info")
			}
			if i >= first_global && bind == 0 {
				return fail(label, "local symbol at or after .symtab sh_info")
			}
			if shndx == 0 {
				undef_count += 1
			}
			if bind == 1 && shndx != 0 && name_off > 0 {
				sym_name, name_ok := read_cstring(obj_bytes, str_off + name_off)
				if name_ok && sym_name == "main" {
					seen_main = true
				}
			}
		}
	}
	if !seen_main || undef_count != 15 {
		return fail(label, fmt.tprintf("object output expected global main and 15 SHN_UNDEF symbols, got main=%v undef=%d", seen_main, undef_count))
	}
	return true
}

// End-to-end Linux C FFI verification for `examples/raylib_poc`:
// 1. Builds `raylib_poc` (zero-linker dynamic ELF with auto-discovered imports)
//    and `raylib_poc.o` (`ET_REL` object) with clang, chibicc, and --release,
//    checking byte-for-byte identity between clang and chibicc.
// 2. Compiles `mock_raylib.c` into both `libmockraylib.so` and static archive
//    `libmockraylib.a`, links `raylib_poc.o` + `libmockraylib.a` with `cc -no-pie`,
//    and executes both dynamic and static binaries (debug + release) -> exit 0.
raylib_poc_test :: proc() -> bool {
	interpreter, interp_ok := host_elf_interpreter()
	if !interp_ok {
		interpreter = "/lib64/ld-linux-x86-64.so.2"
	}
	define_interp := fmt.tprintf("ELF_INTERPRETER=%s", interpreter)
	dyn_files: [Compiler][]byte
	obj_files: [Compiler][]byte
	for compiler in Compiler {
		name := COMPILER_NAMES[compiler]
		folder := fmt.tprintf("build/examples/raylib_poc/%s", name)
		state, output := command_to_file({compiler_path_for(name), "--out", folder, "--define", define_interp, "build", "examples/raylib_poc/build.fm"}, fmt.tprintf("build/%s/raylib-poc-build-output", name)) or_return
		if state.exit_code != 0 {
			fmt.eprintfln("formula: the build of examples/raylib_poc by %s failed:\n%s", name, string(output))
			return false
		}
		dyn_path := fmt.tprintf("%s/raylib_poc", folder)
		obj_path := fmt.tprintf("%s/raylib_poc.o", folder)
		dyn_bytes, dyn_err := os.read_entire_file(dyn_path, context.allocator)
		if dyn_err != nil {
			fmt.eprintfln("formula: examples/raylib_poc wrote no %s: %v", dyn_path, dyn_err)
			return false
		}
		obj_bytes, obj_err := os.read_entire_file(obj_path, context.allocator)
		if obj_err != nil {
			fmt.eprintfln("formula: examples/raylib_poc wrote no %s: %v", obj_path, obj_err)
			return false
		}
		dyn_files[compiler] = dyn_bytes
		obj_files[compiler] = obj_bytes
	}
	if string(dyn_files[.Clang]) != string(dyn_files[.Chibicc]) {
		fmt.eprintln("formula: the outputs raylib_poc of examples/raylib_poc from clang and chibicc differ")
		return false
	}
	if string(obj_files[.Clang]) != string(obj_files[.Chibicc]) {
		fmt.eprintln("formula: the outputs raylib_poc.o of examples/raylib_poc from clang and chibicc differ")
		return false
	}

	release_folder :: "build/examples/raylib_poc/release"
	rel_state, rel_output := command_to_file({compiler_path_for("clang"), "--release", "--out", release_folder, "--define", define_interp, "build", "examples/raylib_poc/build.fm"}, "build/clang/raylib-poc-release-build-output") or_return
	if rel_state.exit_code != 0 {
		fmt.eprintfln("formula: the release build of examples/raylib_poc failed:\n%s", string(rel_output))
		return false
	}
	rel_dyn, rel_dyn_err := os.read_entire_file(release_folder + "/raylib_poc", context.allocator)
	if rel_dyn_err != nil {
		fmt.eprintfln("formula: release examples/raylib_poc wrote no raylib_poc: %v", rel_dyn_err)
		return false
	}
	rel_obj, rel_obj_err := os.read_entire_file(release_folder + "/raylib_poc.o", context.allocator)
	if rel_obj_err != nil {
		fmt.eprintfln("formula: release examples/raylib_poc wrote no raylib_poc.o: %v", rel_obj_err)
		return false
	}

	raylib_poc_elf_check(dyn_files[.Clang], obj_files[.Clang], "examples/raylib_poc (debug)") or_return
	raylib_poc_elf_check(rel_dyn, rel_obj, "examples/raylib_poc (release)") or_return

	// Build shared `.so` and static archive `.a` from `mock_raylib.c`, link and execute both debug & release.
	clang_folder :: "build/examples/raylib_poc/clang"
	run({"cc", "-O2", "-shared", "-fPIC", "examples/raylib_poc/mock_raylib.c", "-o", clang_folder + "/libmockraylib.so"}) or_return
	run({"cc", "-O2", "-shared", "-fPIC", "examples/raylib_poc/mock_raylib.c", "-o", release_folder + "/libmockraylib.so"}) or_return
	run({"cc", "-O2", "-c", "examples/raylib_poc/mock_raylib.c", "-o", clang_folder + "/mock_raylib.o"}) or_return
	run({"ar", "rcs", clang_folder + "/libmockraylib.a", clang_folder + "/mock_raylib.o"}) or_return
	run({"cc", "-no-pie", clang_folder + "/raylib_poc.o", clang_folder + "/libmockraylib.a", "-o", clang_folder + "/raylib_poc_static"}) or_return
	run({"cc", "-no-pie", release_folder + "/raylib_poc.o", clang_folder + "/libmockraylib.a", "-o", release_folder + "/raylib_poc_static"}) or_return

	for bin_path in ([4]string{
		clang_folder + "/raylib_poc",
		release_folder + "/raylib_poc",
		clang_folder + "/raylib_poc_static",
		release_folder + "/raylib_poc_static",
	}) {
		run_state, run_output := command_to_file({bin_path}, "build/examples/raylib_poc/run-output") or_return
		if run_state.exit_code != 0 {
			fmt.eprintfln("formula: %s exited with %d:\n%s", bin_path, run_state.exit_code, string(run_output))
			return false
		}
	}
	return true
}

windows_pe_headers_check :: proc(bytes: []byte, name: string) -> bool {
	fail :: proc(name: string, fact: string) -> bool {
		fmt.eprintfln("formula: %s: %s", name, fact)
		return false
	}
	if len(bytes) < 0x400 || bytes[0] != 'M' || bytes[1] != 'Z' {
		return fail(name, "no DOS header")
	}
	pe := read_u32(bytes, 0x3C)
	if pe < 0 || pe + 24 + 240 > len(bytes) || string(bytes[pe:pe + 4]) != "PE\x00\x00" {
		return fail(name, "no PE signature")
	}
	if read_u16(bytes, pe + 4) != 0x8664 {
		return fail(name, "the machine is not x86-64")
	}
	section_count := read_u16(bytes, pe + 6)
	optional := pe + 24
	if read_u16(bytes, pe + 20) != 240 || read_u16(bytes, optional) != 0x20B {
		return fail(name, "the optional header is not of PE32+")
	}
	if read_u16(bytes, pe + 22) & 0x0001 != 0 {
		return fail(name, "base relocations are marked stripped")
	}
	if read_u16(bytes, optional + 40) < 6 || read_u16(bytes, optional + 48) < 6 {
		return fail(name, "Windows OS/subsystem major version must be at least 6")
	}
	if read_u16(bytes, optional + 68) != 3 {
		return fail(name, "the subsystem is not IMAGE_SUBSYSTEM_WINDOWS_CUI (3)")
	}
	if read_u32(bytes, optional + 108) != 16 {
		return fail(name, "the optional header does not have 16 data directories")
	}
	base := read_u64(bytes, optional + 24)
	section_align := read_u32(bytes, optional + 32)
	file_align := read_u32(bytes, optional + 36)
	image_size := read_u32(bytes, optional + 56)
	if base % 0x10000 != 0 || section_align != 0x1000 || file_align != 0x200 || image_size % section_align != 0 {
		return fail(name, "the base or the alignments are not those of the writer")
	}
	table := optional + 240
	if section_count < 0 || table + 40 * section_count > len(bytes) {
		return fail(name, "the section table runs past the file")
	}
	sections := make([]Efi_Section, section_count)
	next_place := read_u32(bytes, optional + 60)
	next_place = (next_place + section_align - 1) &~ (section_align - 1)
	have_idata := false
	for &section, index in sections {
		at := table + 40 * index
		section = {
			name      = strings.trim_right(string(bytes[at:at + 8]), "\x00"),
			size      = read_u32(bytes, at + 8),
			place     = read_u32(bytes, at + 12),
			file_size = read_u32(bytes, at + 16),
			file_at   = read_u32(bytes, at + 20),
			flags     = read_u32(bytes, at + 36),
		}
		if section.place != next_place || section.file_at % file_align != 0 || section.file_at + section.file_size > len(bytes) || section.file_size < section.size {
			return fail(name, fmt.tprintf("the section %s is out of its place", section.name))
		}
		if section.name == ".idata" {
			have_idata = true
			if (section.flags & 0xC0000000) != 0xC0000000 {
				return fail(name, ".idata section is not readable and writable")
			}
		}
		next_place = section.place + ((section.size + section_align - 1) &~ (section_align - 1))
	}
	if !have_idata {
		return fail(name, "missing .idata section")
	}
	if next_place != image_size {
		return fail(name, "the size of the image is not the end of its last section")
	}

	// Entry point lies in an executable section and starts with the Windows entry stub.
	entry := read_u32(bytes, optional + 16)
	entry_in_code := false
	for section in sections {
		if entry >= section.place && entry < section.place + section.size && section.flags & 0x20000000 != 0 {
			entry_in_code = true
		}
	}
	if !entry_in_code {
		return fail(name, "the entry is not in a section that runs")
	}
	entry_file := efi_file_at(sections, entry, 32)
	if entry_file < 0 || bytes[entry_file] != 0x31 || bytes[entry_file + 1] != 0xED || bytes[entry_file + 2] != 0x48 {
		return fail(name, "entry point does not start with the Windows startup stub")
	}

	// Data Directories 1 (Import Directory Table) and 12 (Import Address Table).
	idt_rva := read_u32(bytes, optional + 112 + 8 * 1)
	idt_size := read_u32(bytes, optional + 112 + 8 * 1 + 4)
	iat_rva := read_u32(bytes, optional + 112 + 8 * 12)
	iat_size := read_u32(bytes, optional + 112 + 8 * 12 + 4)
	idt_file := efi_file_at(sections, idt_rva, idt_size)
	iat_file := efi_file_at(sections, iat_rva, iat_size)
	if idt_size < 40 || idt_size % 20 != 0 || idt_file < 0 {
		return fail(name, "Import Directory Table (Data Directory 1) is missing or malformed")
	}
	if iat_size < 16 || iat_size % 8 != 0 || iat_file < 0 {
		return fail(name, "Import Address Table (Data Directory 12) is missing or malformed")
	}

	seen_kernel32 := false
	required_names := [5]string{"CreateFileW", "WriteFile", "VirtualAlloc", "QueryPerformanceCounter", "ExitProcess"}
	seen_required: [5]bool
	for offset := 0; offset + 20 <= idt_size; offset += 20 {
		ilt := read_u32(bytes, idt_file + offset + 0)
		dll_name_rva := read_u32(bytes, idt_file + offset + 12)
		first_thunk := read_u32(bytes, idt_file + offset + 16)
		if ilt == 0 && dll_name_rva == 0 && first_thunk == 0 {
			break
		}
		if first_thunk < iat_rva || first_thunk >= iat_rva + iat_size {
			return fail(name, "descriptor FirstThunk is outside Data Directory 12 IAT range")
		}
		dll_name_file := efi_file_at(sections, dll_name_rva, 1)
		dll_name, dll_ok := read_cstring(bytes, dll_name_file)
		if !dll_ok {
			return fail(name, "malformed DLL name in .idata")
		}
		if strings.equal_fold(dll_name, "kernel32.dll") {
			seen_kernel32 = true
		}
		for thunk_index := 0; ; thunk_index += 1 {
			ilt_file := efi_file_at(sections, ilt + thunk_index * 8, 8)
			thunk_file := efi_file_at(sections, first_thunk + thunk_index * 8, 8)
			if ilt_file < 0 || thunk_file < 0 {
				return fail(name, "ILT or IAT thunk runs outside sections")
			}
			ilt_val := read_u64(bytes, ilt_file)
			iat_val := read_u64(bytes, thunk_file)
			if ilt_val != iat_val {
				return fail(name, "on-disk ILT and IAT entries disagree")
			}
			if ilt_val == 0 {
				break
			}
			hint_rva := int(ilt_val)
			if hint_rva % 2 != 0 {
				return fail(name, "Hint/Name entry is not 2-byte aligned")
			}
			hint_file := efi_file_at(sections, hint_rva, 3)
			sym_name, sym_ok := read_cstring(bytes, hint_file + 2)
			if hint_file < 0 || !sym_ok {
				return fail(name, "malformed Hint/Name entry in .idata")
			}
			for req_name, req_idx in required_names {
				if sym_name == req_name {
					seen_required[req_idx] = true
				}
			}
		}
	}
	if !seen_kernel32 {
		return fail(name, "missing kernel32.dll import descriptor")
	}
	for req_name, req_idx in required_names {
		if !seen_required[req_idx] {
			return fail(name, fmt.tprintf("missing expected kernel32.dll import %q in .idata", req_name))
		}
	}

	// Base relocations (Data Directory 5).
	relocations := read_u32(bytes, optional + 112 + 8 * 5)
	relocations_size := read_u32(bytes, optional + 112 + 8 * 5 + 4)
	at := efi_file_at(sections, relocations, relocations_size)
	if relocations_size == 0 || at < 0 {
		return fail(name, "no base relocations in a section")
	}
	count := 0
	end := at + relocations_size
	for at < end {
		page := read_u32(bytes, at)
		block := read_u32(bytes, at + 4)
		if page % section_align != 0 || block < 8 || block % 4 != 0 || at + block > end {
			return fail(name, "a block of the base relocations is malformed")
		}
		for entry_at := at + 8; entry_at < at + block; entry_at += 2 {
			word := read_u16(bytes, entry_at)
			kind := word >> 12
			if kind == 0 {
				continue
			}
			target := efi_file_at(sections, page + (word & 0xFFF), 8)
			if kind != 10 || target < 0 {
				return fail(name, fmt.tprintf("the relocation at 0x%x does not name an address of the image", page + (word & 0xFFF)))
			}
			value := read_u64(bytes, target)
			if value < base + 0x1000 || value >= base + u64(image_size) {
				return fail(name, fmt.tprintf("the relocation at 0x%x does not name an address of the image", page + (word & 0xFFF)))
			}
			count += 1
		}
		at += block
	}
	if count == 0 {
		return fail(name, "the base relocations name no word")
	}
	return true
}

// The inputs of the boot program of modus that its build gives (#load):
// placeholders of the sizes that it checks, by paths from the folder of its files.
MODUS_BOOT_INPUTS :: "build/modus_boot_inputs"

// The command that writes boot.efi of examples/modus_boot into a folder,
// after it writes the placeholder inputs. It needs the translated tree of modus.
modus_boot_command :: proc(compiler: string, folder: string) -> (command: []string, ok: bool) {
	if error := os.make_directory_all(MODUS_BOOT_INPUTS); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create %s: %v", MODUS_BOOT_INPUTS, error)
		return nil, false
	}
	inputs := [3]struct {
		name: string,
		size: int,
	}{{"kernel.module", 64}, {"boot.image", 64}, {"system_key.bin", 40}}
	for input in inputs {
		path := fmt.tprintf("%s/%s", MODUS_BOOT_INPUTS, input.name)
		if error := os.write_entire_file(path, make([]byte, input.size)); error != nil {
			fmt.eprintfln("formula: cannot write %s: %v", path, error)
			return nil, false
		}
	}
	from_boot := "../../../" + MODUS_BOOT_INPUTS
	list: [dynamic]string
	append(&list, compiler, "--collection", "modus=build/modus/library/modus", "--collection", "internal=build/modus/library/internal")
	append(&list, "--collection", "modulus=build/modus/modulus", "--define", "TARGET_OS=Freestanding")
	append(&list, "--define", fmt.tprintf("KERNEL_MODULE=%s/kernel.module", from_boot))
	append(&list, "--define", fmt.tprintf("BOOT_IMAGE=%s/boot.image", from_boot))
	append(&list, "--define", fmt.tprintf("SYSTEM_KEY=%s/system_key.bin", from_boot))
	append(&list, "--out", folder, "build", "examples/modus_boot/build.fm")
	return list[:], true
}

// The boot program of modus, built by formula: the two compilers write the
// same boot.efi, and its headers read back as those of hello.efi.
modus_boot_test :: proc() -> bool {
	files: [Compiler][]byte
	for compiler in Compiler {
		name := COMPILER_NAMES[compiler]
		folder := fmt.tprintf("build/examples/%s", name)
		command := modus_boot_command(fmt.tprintf("build/%s/formula", name), folder) or_return
		state, output := command_to_file(command, fmt.tprintf("build/%s/build-output", name)) or_return
		if state.exit_code != 0 {
			fmt.eprintfln("formula: the build of examples/modus_boot by %s failed:\n%s", name, string(output))
			return false
		}
		path := fmt.tprintf("%s/boot.efi", folder)
		bytes, read_error := os.read_entire_file(path, context.allocator)
		if read_error != nil {
			fmt.eprintfln("formula: the build of examples/modus_boot wrote no %s: %v", path, read_error)
			return false
		}
		files[compiler] = bytes
	}
	if string(files[.Clang]) != string(files[.Chibicc]) {
		fmt.eprintln("formula: the outputs boot.efi of examples/modus_boot from clang and chibicc differ")
		return false
	}
	return efi_headers_check(files[.Clang], "examples/modus_boot/boot.efi")
}

read_u16 :: proc(bytes: []byte, at: int) -> int {
	return at >= 0 && at + 2 <= len(bytes) ? int(bytes[at]) | int(bytes[at + 1]) << 8 : -1
}

read_u32 :: proc(bytes: []byte, at: int) -> int {
	return at >= 0 && at + 4 <= len(bytes) ? read_u16(bytes, at) | read_u16(bytes, at + 2) << 16 : -1
}

read_u64 :: proc(bytes: []byte, at: int) -> u64 {
	return at >= 0 && at + 8 <= len(bytes) ? u64(read_u32(bytes, at)) | u64(read_u32(bytes, at + 4)) << 32 : 0
}

Efi_Section :: struct {
	name:      string,
	place:     int,
	size:      int,
	file_at:   int,
	file_size: int,
	flags:     int,
}

// The file at the address place from the base, or -1 past each section.
efi_file_at :: proc(sections: []Efi_Section, place: int, size: int) -> int {
	for section in sections {
		if place >= section.place && place + size <= section.place + section.size {
			return section.file_at + place - section.place
		}
	}
	return -1
}

efi_headers_check :: proc(bytes: []byte, name: string) -> bool {
	fail :: proc(name: string, fact: string) -> bool {
		fmt.eprintfln("formula: %s: %s", name, fact)
		return false
	}
	if len(bytes) < 0x400 || bytes[0] != 'M' || bytes[1] != 'Z' {
		return fail(name, "no DOS header")
	}
	pe := read_u32(bytes, 0x3C)
	if pe < 0 || pe + 24 + 240 > len(bytes) || string(bytes[pe:pe + 4]) != "PE\x00\x00" {
		return fail(name, "no PE signature")
	}
	if read_u16(bytes, pe + 4) != 0x8664 {
		return fail(name, "the machine is not x86-64")
	}
	section_count := read_u16(bytes, pe + 6)
	optional := pe + 24
	if read_u16(bytes, pe + 20) != 240 || read_u16(bytes, optional) != 0x20B {
		return fail(name, "the optional header is not of PE32+")
	}
	if read_u16(bytes, pe + 22) & 0x0001 != 0 {
		return fail(name, "base relocations are marked stripped")
	}
	if read_u16(bytes, optional + 68) != 10 {
		return fail(name, "the subsystem is not EFI_APPLICATION (10)")
	}
	if read_u32(bytes, optional + 108) != 16 {
		return fail(name, "the optional header does not have 16 data directories")
	}
	base := read_u64(bytes, optional + 24)
	section_align := read_u32(bytes, optional + 32)
	file_align := read_u32(bytes, optional + 36)
	image_size := read_u32(bytes, optional + 56)
	if base % 0x10000 != 0 || section_align != 0x1000 || file_align != 0x200 || image_size % section_align != 0 {
		return fail(name, "the base or the alignments are not those of the writer")
	}
	table := optional + 240
	if section_count < 0 || table + 40 * section_count > len(bytes) {
		return fail(name, "the section table runs past the file")
	}
	sections := make([]Efi_Section, section_count)
	next_place := read_u32(bytes, optional + 60)
	next_place = (next_place + section_align - 1) &~ (section_align - 1)
	for &section, index in sections {
		at := table + 40 * index
		section = {
			name      = strings.trim_right(string(bytes[at:at + 8]), "\x00"),
			size      = read_u32(bytes, at + 8),
			place     = read_u32(bytes, at + 12),
			file_size = read_u32(bytes, at + 16),
			file_at   = read_u32(bytes, at + 20),
			flags     = read_u32(bytes, at + 36),
		}
		// The sections follow each other in memory with no gap, as PE asks, and lie in the file.
		if section.place != next_place || section.file_at % file_align != 0 || section.file_at + section.file_size > len(bytes) || section.file_size < section.size {
			return fail(name, fmt.tprintf("the section %s is out of its place", section.name))
		}
		next_place = section.place + ((section.size + section_align - 1) &~ (section_align - 1))
	}
	if next_place != image_size {
		return fail(name, "the size of the image is not the end of its last section")
	}
	// The entry: in a section that runs.
	entry := read_u32(bytes, optional + 16)
	entry_in_code := false
	for section in sections {
		if entry >= section.place && entry < section.place + section.size && section.flags & 0x20000000 != 0 {
			entry_in_code = true
		}
	}
	if !entry_in_code {
		return fail(name, "the entry is not in a section that runs")
	}
	// The base relocations: blocks of entries DIR64 (10) or ABSOLUTE (0); each
	// word that one names is an address of the image at the preferred base.
	relocations := read_u32(bytes, optional + 112 + 8 * 5)
	relocations_size := read_u32(bytes, optional + 112 + 8 * 5 + 4)
	at := efi_file_at(sections, relocations, relocations_size)
	if relocations_size == 0 || at < 0 {
		return fail(name, "no base relocations in a section")
	}
	count := 0
	end := at + relocations_size
	for at < end {
		page := read_u32(bytes, at)
		block := read_u32(bytes, at + 4)
		if page % section_align != 0 || block < 8 || block % 4 != 0 || at + block > end {
			return fail(name, "a block of the base relocations is malformed")
		}
		for entry_at := at + 8; entry_at < at + block; entry_at += 2 {
			word := read_u16(bytes, entry_at)
			kind := word >> 12
			if kind == 0 {
				continue
			}
			target := efi_file_at(sections, page + (word & 0xFFF), 8)
			if kind != 10 || target < 0 {
				return fail(name, fmt.tprintf("the relocation at 0x%x does not name an address of the image", page + (word & 0xFFF)))
			}
			value := read_u64(bytes, target)
			if value < base + 0x1000 || value >= base + u64(image_size) {
				return fail(name, fmt.tprintf("the relocation at 0x%x does not name an address of the image", page + (word & 0xFFF)))
			}
			count += 1
		}
		at += block
	}
	if count == 0 {
		return fail(name, "the base relocations name no word")
	}
	return true
}

// efi-run: the EFI application of examples/efi_hello in QEMU with the OVMF
// firmware, headless: the console of the firmware comes on the serial port,
// the application prints its line and turns the machine off. Opt-in: it
// needs the dev shell efi (nix develop .#efi), which gives qemu-system-x86_64
// and OVMF_FD; the command test does not run it.
efi_run :: proc() -> bool {
	firmware, found := os.lookup_env("OVMF_FD", context.allocator)
	if !found || firmware == "" {
		fmt.eprintln("formula: OVMF_FD names no firmware: run the command in the dev shell efi (nix develop .#efi)")
		return false
	}
	sources := sources_collect() or_return
	compiler_build(.Clang, false, sources) or_return
	translate() or_return
	hello := efi_firmware_run(firmware, {"build/clang/formula", "--out", EFI_RUN_BOOT, "build", "examples/efi_hello/build.fm"}, "hello.efi", 120) or_return
	if hello.exit_code != 0 || !strings.contains(hello.output, "hello from formula") {
		fmt.eprintfln("formula: QEMU ran examples/efi_hello with the exit code %d and the output:\n%s", hello.exit_code, hello.output)
		return false
	}
	fmt.println("efi-run: the firmware ran examples/efi_hello: hello from formula")
	// The boot program of modus, with the placeholder inputs: it starts, reads
	// its image through the protocols of the firmware, then refuses the key of
	// the placeholder and waits on its boot display, until the timeout.
	command := modus_boot_command("build/clang/formula", EFI_RUN_BOOT) or_return
	boot := efi_firmware_run(firmware, command, "boot.efi", 30) or_return
	if !strings.contains(boot.output, "boot program: started") || !strings.contains(boot.output, "the key number of the boot program is not 1 to 64") {
		fmt.eprintfln("formula: QEMU ran examples/modus_boot with the output:\n%s", boot.output)
		return false
	}
	fmt.println("efi-run: the firmware ran the boot program of modus up to the check of its placeholder key")
	return true
}

EFI_RUN_BOOT :: "build/efi_run/volume/EFI/BOOT"

Firmware_Run :: struct {
	exit_code: int,
	output:    string,
}

// Builds an application with a command into the boot folder of the volume,
// names it BOOTX64.EFI, which the firmware starts, and runs QEMU for at most
// seconds. An application that turns the machine off ends QEMU before.
efi_firmware_run :: proc(firmware: string, command: []string, name: string, seconds: int) -> (result: Firmware_Run, ok: bool) {
	if error := os.make_directory_all(EFI_RUN_BOOT); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create %s: %v", EFI_RUN_BOOT, error)
		return
	}
	state, output := command_to_file(command, "build/efi_run/build-output") or_return
	if state.exit_code != 0 {
		fmt.eprintfln("formula: the build of %s failed:\n%s", name, string(output))
		return
	}
	if error := os.rename(fmt.tprintf("%s/%s", EFI_RUN_BOOT, name), EFI_RUN_BOOT + "/BOOTX64.EFI"); error != nil {
		fmt.eprintfln("formula: cannot name %s BOOTX64.EFI: %v", name, error)
		return
	}
	run_state, run_output := command_to_file({
		"timeout", fmt.tprint(seconds), "qemu-system-x86_64", "-machine", "q35,accel=kvm:tcg", "-m", "512",
		"-nographic", "-no-reboot", "-net", "none", "-bios", firmware,
		"-drive", "format=raw,file=fat:rw:build/efi_run/volume",
	}, "build/efi_run/run-output") or_return
	return {run_state.exit_code, string(run_output)}, true
}
