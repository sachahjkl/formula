package formula_tool

import "core:fmt"
import "core:os"
import "core:strings"

SANITIZE_FOLDER :: "build/sanitize"
SANITIZE_COMPILER :: "build/sanitize/formula"

// Builds the ASan + UBSan compiler binary into build/sanitize/formula.
sanitize_build :: proc() -> bool {
	when ODIN_OS == .Windows {
		fmt.eprintln("formula: sanitize is supported on Linux hosts only")
		return false
	} else {
		cc := os.get_env("BENCHMARK_CC", context.allocator)
		if cc == "" {
			fmt.eprintln("formula: BENCHMARK_CC names no C compiler: run sanitize in the dev shell (nix develop)")
			return false
		}
		_ = sources_collect() or_return
		if error := os.make_directory_all(SANITIZE_FOLDER); error != nil && error != .Exist {
			fmt.eprintfln("formula: cannot create the folder %s: %v", SANITIZE_FOLDER, error)
			return false
		}

		// -fno-sanitize-recover=all ensures any UBSan finding fails the process immediately.
		run({
			cc,
			"-std=c11",
			"-DFORMULA_SANITIZE",
			"-fsanitize=address,undefined",
			"-fno-sanitize-recover=all",
			"-fno-omit-frame-pointer",
			"-Wall",
			"-Wextra",
			"-Werror",
			"-Isrc",
			"-O1",
			"-g",
			"src/formula.c",
			"-lpthread",
			"-o",
			SANITIZE_COMPILER,
		}) or_return
		return true
	}
}

// Builds the compiler on Linux with AddressSanitizer + UndefinedBehaviorSanitizer
// (-DFORMULA_SANITIZE) using BENCHMARK_CC (the libc-backed clang from the dev shell),
// then exercises the test suite, multi-threaded schedules, examples, and doc commands.
sanitize :: proc() -> bool {
	when ODIN_OS == .Windows {
		fmt.eprintln("formula: sanitize is supported on Linux hosts only")
		return false
	} else {
		sanitize_build() or_return

		// 1. Full test suite (debug + release, in-memory runner, error tests, #run).
		run({SANITIZE_COMPILER, "test", "tests"}) or_return

		// 2. Multi-threaded and chunked schedules across every tests/*.fm (debug + release).
		entries := entries_sorted("tests") or_return
		file_count := 0
		for entry in entries {
			if entry.type != .Regular || !strings.has_suffix(entry.name, ".fm") {
				continue
			}
			file_count += 1
			path := fmt.tprintf("tests/%s", entry.name)
			// Error test files intentionally return exit code 1; a sanitizer abort exits with != 0/1
			// or prints an ASan/UBSan report, so check exit code and output for sanitizer errors.
			schedules := [2][]string{
				{SANITIZE_COMPILER, "--threads", "16", "--chunk-tokens", "16", "--schedule-seed", fmt.tprint(file_count), "code", path},
				{SANITIZE_COMPILER, "--release", "--threads", "16", "--schedule-seed", fmt.tprint(file_count + 1), "code", path},
			}
			for schedule in schedules {
				state, output := command_to_file(schedule, SANITIZE_FOLDER + "/schedule-output") or_return
				text := string(output)
				if (state.exit_code != 0 && state.exit_code != 1) ||
				   strings.contains(text, "AddressSanitizer") ||
				   strings.contains(text, "LeakSanitizer") ||
				   strings.contains(text, "runtime error:") {
					fmt.eprintfln("formula: sanitizer failure on %s (%v, exit %d):\n%s", path, schedule, state.exit_code, text)
					return false
				}
			}
		}
		if file_count == 0 {
			fmt.eprintln("formula: tests has no .fm file")
			return false
		}

		// 3. Build and run all examples (debug + release, 16 threads) under sanitizers.
		if !os.exists(MODUS_FOLDER) {
			translate() or_return
		}
		for example in EXAMPLES {
			for release_mode in ([2]bool{false, true}) {
				mode := release_mode ? "release" : "debug"
				out_folder := fmt.tprintf("%s/examples/%s", SANITIZE_FOLDER, mode)
				cmd: [dynamic]string
				append(&cmd, SANITIZE_COMPILER, "--threads", "16")
				if release_mode {
					append(&cmd, "--release")
				}
				append(&cmd, "--out", out_folder, "build", fmt.tprintf("%s/build.fm", example.folder))
				state, output := command_to_file(cmd[:], SANITIZE_FOLDER + "/build-output") or_return
				if state.exit_code != 0 {
					fmt.eprintfln("formula: sanitize %s build of %s failed:\n%s", mode, example.folder, string(output))
					return false
				}
				run_state, run_output := command_to_file({fmt.tprintf("%s/%s", out_folder, example.program)}, SANITIZE_FOLDER + "/run-output") or_return
				if run_state.exit_code != example.exit_code || string(run_output) != example.output {
					fmt.eprintfln("formula: sanitize %s %s gave exit code %d and output %q", mode, example.folder, run_state.exit_code, string(run_output))
					return false
				}
			}
		}

		// 4. Docs and tokens commands under sanitizers.
		tok_state, tok_output := command_to_file({SANITIZE_COMPILER, "tokens", "library/elf/elf.fm"}, SANITIZE_FOLDER + "/tokens-output") or_return
		if tok_state.exit_code != 0 {
			fmt.eprintfln("formula: sanitize tokens failed:\n%s", string(tok_output))
			return false
		}
		doc_state, doc_output := command_to_file({SANITIZE_COMPILER, "docs", "library/elf"}, SANITIZE_FOLDER + "/docs-output") or_return
		if doc_state.exit_code != 0 {
			fmt.eprintfln("formula: sanitize docs failed:\n%s", string(doc_output))
			return false
		}

		fmt.printfln("formula: sanitize passed (%d test files, multi-threaded schedules, %d examples, docs/tokens)", file_count, len(EXAMPLES))
		return true
	}
}
