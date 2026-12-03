package formula_tool

import "core:fmt"
import "core:os"
import "core:strings"

Compiler :: enum {
	Clang,
	Chibicc,
}

COMPILER_NAMES := [Compiler]string {
	.Clang   = "clang",
	.Chibicc = "chibicc",
}

CLANG_FLAGS :: []string {
	"-std=c11", "-ffreestanding", "-fno-builtin", "-nostdinc", "-fno-stack-protector",
	"-fno-pic", "-fno-pie", "-Wall", "-Wextra", "-Werror", "-Isrc",
}

COMPILER_BINARY :: "formula.exe" when ODIN_OS == .Windows else "formula"

compiler_path_for :: proc(folder_name: string) -> string {
	return fmt.tprintf("build/%s/%s", folder_name, COMPILER_BINARY)
}

// Runs a command and waits for it. On a failure it prints the command line and its output.
// If stdout is not nil, it receives the standard output.
run :: proc(command: []string, stdout: ^[]byte = nil) -> bool {
	state, out, err, error := os.process_exec({command = command}, context.allocator)
	if error == nil && state.success && state.exit_code == 0 {
		if stdout != nil {
			stdout^ = out
		}
		return true
	}
	fmt.eprintfln("formula: the command failed: %s", strings.join(command, " "))
	if error != nil {
		fmt.eprintfln("formula: %v", error)
	} else if state.exit_code != 0 {
		fmt.eprintfln("formula: exit code %d", state.exit_code)
	}
	_, _ = os.write(os.stderr, out)
	_, _ = os.write(os.stderr, err)
	return false
}

// The files that a build compiles: src/formula.c, the one translation unit
// that includes each C file, and the assembly files of Linux. Each C file of
// src (except those of modus) must be included by formula.c, so that a new
// file is not left out of the compiler.
UNIT_FILE :: "formula.c"

sources_collect :: proc() -> (sources: []string, ok: bool) {
	entries := entries_sorted("src") or_return
	unit_bytes, unit_error := os.read_entire_file("src/" + UNIT_FILE, context.allocator)
	if unit_error != nil {
		fmt.eprintfln("formula: cannot read src/%s: %v", UNIT_FILE, unit_error)
		return nil, false
	}
	unit := string(unit_bytes)
	list: [dynamic]string
	append(&list, UNIT_FILE)
	for entry in entries {
		if entry.type != .Regular {
			continue
		}
		if strings.has_suffix(entry.name, ".c") && !strings.has_suffix(entry.name, "_modus.c") && entry.name != UNIT_FILE {
			if !strings.contains(unit, fmt.tprintf("#include \"%s\"", entry.name)) {
				fmt.eprintfln("formula: src/%s does not include src/%s", UNIT_FILE, entry.name)
				return nil, false
			}
		} else if strings.has_suffix(entry.name, "_linux.s") {
			when ODIN_OS != .Windows {
				append(&list, entry.name)
			}
		}
	}
	return list[:], true
}

compiler_build :: proc(compiler: Compiler, release: bool, sources: []string, folder_name := "") -> bool {
	folder := fmt.tprintf("build/%s", folder_name != "" ? folder_name : COMPILER_NAMES[compiler])
	object_folder := fmt.tprintf("%s/obj", folder)
	if error := os.make_directory_all(object_folder); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create the folder %s: %v", object_folder, error)
		return false
	}
	when ODIN_OS == .Windows {
		res_path := fmt.tprintf("%s/formula.res", object_folder)
		run({"rc", "/nologo", "/fo", res_path, "src/formula.rc"}) or_return
		command: [dynamic]string
		append(&command, "clang", "-std=c11", "-fno-builtin", "-Wall", "-Wextra", "-Werror", "-Isrc")
		if release {
			append(&command, "-O2")
		} else {
			append(&command, "-O0", "-g")
		}
		append(&command, fmt.tprintf("src/%s", UNIT_FILE), res_path, "-o", fmt.tprintf("%s/%s", folder, COMPILER_BINARY), "-Wl,/STACK:16777216", "-lkernel32", "-lsynchronization")
		return run(command[:])
	} else {
		link: [dynamic]string
		append(&link, "ld", "-static", "-nostdlib", "-e", "_start", "-o", fmt.tprintf("%s/%s", folder, COMPILER_BINARY))
		for source in sources {
			input := fmt.tprintf("src/%s", source)
			object := fmt.tprintf("%s/%s.o", object_folder, source)
			if strings.has_suffix(source, ".s") {
				run({"as", "-o", object, input}) or_return
			} else if compiler == .Clang {
				command: [dynamic]string
				append(&command, "clang")
				append(&command, ..CLANG_FLAGS)
				if release {
					append(&command, "-O2")
				} else {
					append(&command, "-O0", "-g")
				}
				append(&command, "-c", "-o", object, input)
				run(command[:]) or_return
			} else {
				assembly := fmt.tprintf("%s/%s.s", object_folder, strings.trim_suffix(source, ".c"))
				run({"chibicc", "-Isrc", "-S", "-o", assembly, input}) or_return
				run({"as", "-o", object, assembly}) or_return
			}
			append(&link, object)
		}
		return run(link[:])
	}
}

build :: proc(release: bool) -> bool {
	sources := sources_collect() or_return
	when ODIN_OS == .Windows {
		return compiler_build(.Clang, release, sources)
	} else {
		for compiler in Compiler {
			compiler_build(compiler, release, sources) or_return
		}
		return true
	}
}

// Runs "formula code" on a file with its output and its diagnostics in one
// file, then reads that file. A file and not a pipe: the reader of a pipe
// lost the end of the output of a process that ended under load.
run_to_file :: proc(compiler: Compiler, path: string, release := false) -> (state: os.Process_State, output: []byte, ok: bool) {
	output_path := fmt.tprintf("build/%s/code-output", COMPILER_NAMES[compiler])
	formula := compiler_path_for(COMPILER_NAMES[compiler])
	if release {
		return command_to_file({formula, "--release", "code", path}, output_path)
	}
	return command_to_file({formula, "code", path}, output_path)
}

// Whether two outputs (exit code, then output) are the same bytes; else it
// reports the first byte that differs and both outputs.
outputs_same :: proc(path, what: string, a, b: []byte) -> bool {
	offset := 0
	for offset < len(a) && offset < len(b) && a[offset] == b[offset] {
		offset += 1
	}
	if offset < len(a) || offset < len(b) {
		fmt.eprintfln("formula: %s: the %s differ at byte %d", path, what, offset)
		fmt.eprintfln("first (exit code, then output):\n%s", string(a))
		fmt.eprintfln("second (exit code, then output):\n%s", string(b))
		return false
	}
	return true
}

// Runs a command with its output and its diagnostics in one file, then reads it.
command_to_file :: proc(command: []string, output_path: string) -> (state: os.Process_State, output: []byte, ok: bool) {
	// .Inheritable is required on Windows so child processes receive valid stdout/stderr handles.
	file, create_error := os.open(output_path, {.Read, .Write, .Create, .Trunc, .Inheritable}, os.Permissions_Default_File)
	if create_error != nil {
		fmt.eprintfln("formula: cannot create %s: %v", output_path, create_error)
		return
	}
	process, start_error := os.process_start({
		command = command,
		stdout = file,
		stderr = file,
	})
	os.close(file)
	if start_error != nil {
		fmt.eprintfln("formula: cannot run the compiler: %v", start_error)
		return
	}
	wait_error: os.Error
	state, wait_error = os.process_wait(process)
	if wait_error != nil {
		fmt.eprintfln("formula: cannot wait for the compiler: %v", wait_error)
		return
	}
	read_error: os.Error
	output, read_error = os.read_entire_file(output_path, context.allocator)
	if read_error != nil {
		fmt.eprintfln("formula: cannot read %s: %v", output_path, read_error)
		return
	}
	ok = true
	return
}

// The tests of each compiler, then the outputs of the two compilers for each tests/*.fm, byte for byte.
test :: proc(release: bool) -> bool {
	build(release) or_return
	clang_formula := compiler_path_for("clang")
	when ODIN_OS == .Windows {
		run({clang_formula, "test", "tests"}) or_return
	} else {
		for compiler in Compiler {
			run({compiler_path_for(COMPILER_NAMES[compiler]), "test", "tests"}) or_return
		}
	}
	// The compiler that ships is the clang one with -O2: its tests run too.
	// The -O0 build hid a frame of two programs that passed the stack.
	if !release {
		sources := sources_collect() or_return
		compiler_build(.Clang, true, sources, "clang-optimised") or_return
		run({compiler_path_for("clang-optimised"), "test", "tests"}) or_return
	}
	entries := entries_sorted("tests") or_return
	file_count := 0
	for entry in entries {
		if entry.type != .Regular || !strings.has_suffix(entry.name, ".fm") {
			continue
		}
		file_count += 1
		path := fmt.tprintf("tests/%s", entry.name)
		// A file of an error test does not compile: the two compilers must
		// then give the same diagnostic and the same exit code.
		outputs: [Compiler][]byte
		states: [Compiler]os.Process_State
		when ODIN_OS == .Windows {
			state, output := run_to_file(.Clang, path) or_return
			outputs[.Clang] = transmute([]byte)fmt.tprintf("%d\n%s", state.exit_code, string(output))
			states[.Clang] = state
		} else {
			for compiler in Compiler {
				state, output := run_to_file(compiler, path) or_return
				outputs[compiler] = transmute([]byte)fmt.tprintf("%d\n%s", state.exit_code, string(output))
				states[compiler] = state
			}
			if !outputs_same(path, "outputs of clang and chibicc", outputs[.Clang], outputs[.Chibicc]) {
				fmt.eprintfln("clang: %v", states[.Clang])
				fmt.eprintfln("chibicc: %v", states[.Chibicc])
				return false
			}
		}
		a := outputs[.Clang]
		// The same bytes on 1 thread, on 16 threads in a shuffled order of jobs,
		// and with the lexer and the parse in chunks (16 tokens, 64 bytes), which
		// each test file passes.
		schedules := [3][]string{
			{clang_formula, "--threads", "1", "code", path},
			{clang_formula, "--threads", "16", "--schedule-seed", fmt.tprint(file_count), "code", path},
			{clang_formula, "--threads", "16", "--chunk-tokens", "16", "--schedule-seed", fmt.tprint(file_count + 1), "code", path},
		}
		for schedule in schedules {
			state, output := command_to_file(schedule, "build/clang/schedule-output") or_return
			got := fmt.tprintf("%d\n%s", state.exit_code, string(output))
			if got != string(a) {
				fmt.eprintfln("formula: %s: the output of %v differs from the default schedule", path, schedule)
				return false
			}
		}
		// The release mode too: its passes append values and blocks, so an
		// order of evaluation of C or a write into a moved array shows there
		// first. The two compilers, then 1 thread vs 16 threads in a shuffled order.
		release_outputs: [Compiler][]byte
		when ODIN_OS == .Windows {
			rel_state, rel_output := run_to_file(.Clang, path, true) or_return
			release_outputs[.Clang] = transmute([]byte)fmt.tprintf("%d\n%s", rel_state.exit_code, string(rel_output))
		} else {
			for compiler in Compiler {
				state, output := run_to_file(compiler, path, true) or_return
				release_outputs[compiler] = transmute([]byte)fmt.tprintf("%d\n%s", state.exit_code, string(output))
			}
			outputs_same(path, "release outputs of clang and chibicc", release_outputs[.Clang], release_outputs[.Chibicc]) or_return
		}
		single := []string{clang_formula, "--release", "--threads", "1", "code", path}
		single_state, single_output := command_to_file(single, "build/clang/schedule-output") or_return
		single_got := transmute([]byte)fmt.tprintf("%d\n%s", single_state.exit_code, string(single_output))
		outputs_same(path, "release outputs on default threads and on 1 thread", release_outputs[.Clang], single_got) or_return
		threaded := []string{clang_formula, "--release", "--threads", "16", "--schedule-seed", fmt.tprint(file_count + 2), "code", path}
		threaded_state, threaded_output := command_to_file(threaded, "build/clang/schedule-output") or_return
		threaded_got := transmute([]byte)fmt.tprintf("%d\n%s", threaded_state.exit_code, string(threaded_output))
		outputs_same(path, "release outputs on 1 thread and on 16 threads in a shuffled order", single_got, threaded_got) or_return
	}
	if file_count == 0 {
		fmt.eprintln("formula: tests has no .fm file")
		return false
	}
	cli_test() or_return
	when ODIN_OS == .Windows {
		efi_test() or_return
		windows_pe_test() or_return
		visualiser_test() or_return
		stdlib_os_test() or_return
		http_server_test() or_return
		selfhost_test() or_return
		self_tool() or_return
		return raylib_windows_test()
	} else {
		// The example of the first module builds with the translated tree of modus.
		translate() or_return
		examples_test() or_return
		efi_test() or_return
		modus_boot_test() or_return
		windows_pe_test() or_return
		visualiser_test() or_return
		stdlib_os_test() or_return
		image_gen_test() or_return
		http_server_test() or_return
		selfhost_test() or_return
		self_tool() or_return
		raylib_test() or_return
		modus_host_tests() or_return
		module_run_test() or_return
		elf_symbols_test() or_return
		return docs_verify()
	}
}

// Verifies CLI help formatting (clean plain text with zero ANSI escapes when
// redirected), single-file `formula test <file.fm>`, and on Windows that
// `formula.exe` embeds its PE32+ `.rsrc` icon and version info directory.
cli_test :: proc() -> bool {
	clang_formula := compiler_path_for("clang")
	help_state, help_output := command_to_file({clang_formula, "--help"}, "build/clang/help-output") or_return
	help_text := string(help_output)
	if help_state.exit_code != 0 {
		fmt.eprintfln("formula: --help exited with %d:\n%s", help_state.exit_code, help_text)
		return false
	}
	if strings.contains(help_text, "\x1b") {
		fmt.eprintln("formula: non-TTY --help output unexpectedly contained ANSI escape sequences")
		return false
	}
	for required in ([4]string{"Usage", "Commands", "Options", "Examples"}) {
		if !strings.contains(help_text, required) {
			fmt.eprintfln("formula: --help output missing section %q", required)
			return false
		}
	}
	ver_state, ver_output := command_to_file({clang_formula, "--version"}, "build/clang/version-output") or_return
	ver_text, _ := strings.replace_all(string(ver_output), "\r\n", "\n")
	expected_ver := fmt.tprintf("formula %s\n", FORMULA_VERSION)
	if ver_state.exit_code != 0 || ver_text != expected_ver || strings.contains(ver_text, "\x1b") {
		fmt.eprintfln("formula: --version gave exit %d and output %q", ver_state.exit_code, ver_text)
		return false
	}
	single_state, single_output := command_to_file({clang_formula, "test", "tests/arithmetic.fm"}, "build/clang/single-test-output") or_return
	single_text := string(single_output)
	if single_state.exit_code != 0 || single_text != "1 of 1 test files pass\n" || strings.contains(single_text, "\x1b") {
		fmt.eprintfln("formula: single-file test gave exit %d and output %q", single_state.exit_code, single_text)
		return false
	}
	when ODIN_OS == .Windows {
		exe_bytes, read_error := os.read_entire_file(clang_formula, context.allocator)
		if read_error != nil {
			fmt.eprintfln("formula: cannot read %s: %v", clang_formula, read_error)
			return false
		}
		pe := read_u32(exe_bytes, 0x3C)
		optional := pe + 24
		rsrc_rva := read_u32(exe_bytes, optional + 112 + 8 * 2)
		rsrc_size := read_u32(exe_bytes, optional + 112 + 8 * 2 + 4)
		if rsrc_rva <= 0 || rsrc_size <= 0 {
			fmt.eprintfln("formula: %s is missing its PE32+ .rsrc icon/version resource directory", clang_formula)
			return false
		}
	}
	return true
}

// The loader of modus runs the module of examples/first_module: the host
// program tools/module_run loads answer.module with the package
// modus:contract/module of the source of modus, and its entry gives 42. The
// ELF wrapper answer, which gave 42 in examples_test, holds the same file
// byte for byte after its first page.
module_run_test :: proc() -> bool {
	source, found := os.lookup_env("MODUS_SOURCE", context.allocator)
	if !found || source == "" {
		fmt.eprintln("formula: MODUS_SOURCE names no source of modus: run the command in the dev shell (nix develop)")
		return false
	}
	if error := os.make_directory_all("build/module_run"); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create build/module_run: %v", error)
		return false
	}
	run({
		"odin", "build", "tools/module_run",
		fmt.tprintf("-collection:modus=%s/src/library/modus", source),
		"-out:build/module_run/module_run", "-vet", "-strict-style",
	}) or_return
	module_path := "build/examples/clang/answer.module"
	state, output := command_to_file({"build/module_run/module_run", module_path}, "build/module_run/run-output") or_return
	if state.exit_code != 42 || string(output) != "entry gave 42\n" {
		fmt.eprintfln("formula: module_run %s gave the exit code %d and the output %q", module_path, state.exit_code, string(output))
		return false
	}
	file, file_error := os.read_entire_file(module_path, context.allocator)
	wrapper, wrapper_error := os.read_entire_file("build/examples/clang/answer", context.allocator)
	if file_error != nil || wrapper_error != nil || len(wrapper) < 0x1000 + len(file) || string(wrapper[0x1000:0x1000 + len(file)]) != string(file) {
		fmt.eprintln("formula: the ELF wrapper answer does not hold answer.module byte for byte after its first page")
		return false
	}
	sys_file, sys_file_error := os.read_entire_file("build/examples/clang/linux_system.module", context.allocator)
	sys_wrapper, sys_wrapper_error := os.read_entire_file("build/examples/clang/linux_system", context.allocator)
	if sys_file_error != nil || sys_wrapper_error != nil || len(sys_wrapper) < 0x1000 + len(sys_file) || string(sys_wrapper[0x1000:0x1000 + len(sys_file)]) != string(sys_file) {
		fmt.eprintln("formula: the ELF wrapper linux_system does not hold linux_system.module byte for byte after its first page")
		return false
	}
	return true
}

// Verifies that ELF executables and wrappers emit non-loaded `.symtab` / `.strtab`
// sections so `readelf`, `nm`, `gdb`, and `perf` resolve procedure names.
elf_symbols_test :: proc() -> bool {
	Check :: struct {
		path:    string,
		symbols: []string,
	}
	checks := [?]Check{
		{"build/examples/clang/hello", {"_start", "main", "write"}},
		{"build/examples/clang/answer", {"_start", "entry"}},
		{
			"build/examples/clang/linux_system",
			{"_start", "__formula_linux_open", "__formula_linux_mmap", "__formula_linux_poll", "entry", "test_files", "test_memory", "test_interprocess"},
		},
	}
	for check in checks {
		out: []byte
		run({"readelf", "-sW", check.path}, &out) or_return
		text := string(out)
		for sym in check.symbols {
			needle := fmt.tprintf(" %s\n", sym)
			if !strings.contains(text, needle) {
				fmt.eprintfln("formula: %s is missing ELF symbol %q in readelf -sW output", check.path, sym)
				return false
			}
		}
	}
	return true
}

// The examples: each compiler runs the build program of each example; the
// two executables, and the other outputs that the example names, are the
// same bytes, and the executable of clang runs with the expected output and
// exit code.
Example :: struct {
	folder:    string,
	program:   string,
	exit_code: int,
	output:    string,
	outputs:   []string, // The other outputs, which the two compilers write with the same bytes.
}

EXAMPLES := [?]Example {
	{"examples/hello", "hello", 7, "hello from formula\n", nil},
	{"examples/commands", "commands", 2, "hello: hello\ngoodbye: goodbye\n", nil},
	{"examples/assert", "assert", 3, "check:34: the value is 10 or more\n", nil},
	{"examples/bounds", "bounds", 4, "sum:35: index 8 is out of the bounds 0..<8\n", nil},
	// Its build program names the translated tree of modus with #collection.
	{"examples/first_module", "answer", 42, "", {"answer.module"}},
	{"examples/linux_system", "linux_system", 0, "linux imports ok\n", {"linux_system.module"}},
}

examples_test :: proc() -> bool {
	// The release mode of the build reaches the workspaces of its build
	// program: at least one release executable differs from its debug one.
	release_differs := false
	for example in EXAMPLES {
		for compiler in Compiler {
			name := COMPILER_NAMES[compiler]
			folder := fmt.tprintf("build/examples/%s", name)
			command: [dynamic]string
			append(&command, fmt.tprintf("build/%s/formula", name), "--out", folder)
			append(&command, "build", fmt.tprintf("%s/build.fm", example.folder))
			state, output := command_to_file(command[:], fmt.tprintf("build/%s/build-output", name)) or_return
			if state.exit_code != 0 {
				fmt.eprintfln("formula: the build of %s by %s failed:\n%s", example.folder, name, string(output))
				return false
			}
		}
		names: [dynamic]string
		append(&names, example.program)
		append(&names, ..example.outputs)
		for file_name in names {
			files: [Compiler][]byte
			for compiler in Compiler {
				path := fmt.tprintf("build/examples/%s/%s", COMPILER_NAMES[compiler], file_name)
				bytes, read_error := os.read_entire_file(path, context.allocator)
				if read_error != nil {
					fmt.eprintfln("formula: the build of %s wrote no %s: %v", example.folder, path, read_error)
					return false
				}
				files[compiler] = bytes
			}
			if string(files[.Clang]) != string(files[.Chibicc]) {
				fmt.eprintfln("formula: the outputs %s of %s from clang and chibicc differ", file_name, example.folder)
				return false
			}
		}
		state, output := command_to_file({fmt.tprintf("build/examples/clang/%s", example.program)}, "build/examples/run-output") or_return
		if state.exit_code != example.exit_code || string(output) != example.output {
			fmt.eprintfln("formula: %s gave the exit code %d and the output %q", example.folder, state.exit_code, string(output))
			return false
		}
		// The same build in the release mode gives the same behaviour.
		release_folder := "build/examples/release"
		release_state, release_build := command_to_file({"build/clang/formula", "--release", "--out", release_folder, "build", fmt.tprintf("%s/build.fm", example.folder)}, "build/clang/build-output") or_return
		if release_state.exit_code != 0 {
			fmt.eprintfln("formula: the release build of %s failed:\n%s", example.folder, string(release_build))
			return false
		}
		release_program := fmt.tprintf("%s/%s", release_folder, example.program)
		run_state, run_output := command_to_file({release_program}, "build/examples/run-output") or_return
		if run_state.exit_code != example.exit_code || string(run_output) != example.output {
			fmt.eprintfln("formula: the release build of %s gave the exit code %d and the output %q", example.folder, run_state.exit_code, string(run_output))
			return false
		}
		debug_bytes, debug_error := os.read_entire_file(fmt.tprintf("build/examples/clang/%s", example.program), context.allocator)
		release_bytes, release_error := os.read_entire_file(release_program, context.allocator)
		if debug_error == nil && release_error == nil && string(debug_bytes) != string(release_bytes) {
			release_differs = true
		}
	}
	if !release_differs {
		fmt.eprintln("formula: each release build of the examples equals its debug build: the release mode does not reach the workspaces of a build program")
		return false
	}
	return true
}
