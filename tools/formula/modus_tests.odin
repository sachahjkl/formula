package formula_tool

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strconv"
import "core:strings"

MODUS_TESTS_FOLDER :: "build/modus_tests"

// Extracts all @(test) procedure names in deterministic file order from *_test.fm files.
modus_collect_test_procs :: proc(folder: string) -> (module_name: string, procs: []string, ok: bool) {
	entries := entries_sorted(folder) or_return
	found_procs: [dynamic]string
	for entry in entries {
		if entry.type != .Regular || !strings.has_suffix(entry.name, ".fm") || entry.name == "_formula_host_test.fm" {
			continue
		}
		bytes, read_err := os.read_entire_file(entry.fullpath, context.allocator)
		if read_err != nil {
			fmt.eprintfln("formula: cannot read %s: %v", entry.fullpath, read_err)
			return "", nil, false
		}
		text := string(bytes)
		lines := strings.split_lines(text)
		if module_name == "" {
			for line in lines {
				trimmed := strings.trim_space(line)
				if strings.has_prefix(trimmed, "module ") {
					module_name = strings.trim_space(trimmed[len("module "):])
					break
				}
			}
		}
		if !strings.has_suffix(entry.name, "_test.fm") {
			continue
		}
		for i := 0; i + 1 < len(lines); i += 1 {
			if strings.trim_space(lines[i]) != "@(test)" {
				continue
			}
			next := strings.trim_space(lines[i + 1])
			sep := strings.index(next, "::")
			if sep <= 0 {
				continue
			}
			rhs := strings.trim_space(next[sep + 2:])
			if !strings.has_prefix(rhs, "proc") {
				continue
			}
			name := strings.trim_space(next[:sep])
			if name != "" {
				append(&found_procs, strings.clone(name))
			}
		}
	}
	slice.sort(found_procs[:])
	return module_name, found_procs[:], true
}

// Translates Modus with standalone freestanding *_test.odin files and executes
// real translated Modus @(test) suites under Formula (debug clang, debug chibicc,
// and --release clang), asserting zero failures and identical check counts.
modus_host_tests :: proc() -> bool {
	when ODIN_OS == .Windows {
		return true
	} else {
		source, found := os.lookup_env("MODUS_SOURCE", context.allocator)
		if !found || source == "" {
			fmt.eprintln("formula: MODUS_SOURCE is not set; skipping modus_host_tests outside nix develop")
			return true
		}
		if !os.exists("build/translate") {
			run({"odin", "build", "tools/translate", "-out:build/translate"}) or_return
		}
		if os.exists(MODUS_TESTS_FOLDER) {
			if err := os.remove_all(MODUS_TESTS_FOLDER); err != nil {
				fmt.eprintfln("formula: cannot remove %s: %v", MODUS_TESTS_FOLDER, err)
				return false
			}
		}
		run({"build/translate", "convert-tests", source, MODUS_TESTS_FOLDER}) or_return

		packages := [16]string{
			"library/modus/contract/operation",
			"library/modus/calendar",
			"library/modus/contract/draw_record",
			"library/modus/contract/byte_order",
			"library/modus/contract/call_outcome",
			"library/modus/contract/boot_info",
			"library/modus/contract/text_encoding",
			"library/modus/contract/datagram",
			"library/modus/contract/errors",
			"library/modus/contract/layout_measure",
			"library/modus/instruction_sets",
			"library/internal/compositor/clipboard",
			"library/internal/compositor/capture_filter",
			"library/internal/clock/clock_model",
			"library/internal/scheduler/share_order",
			"library/internal/storage/block_runs",
		}

		modus_coll := fmt.tprintf("modus=%s/library/modus", MODUS_TESTS_FOLDER)
		internal_coll := fmt.tprintf("internal=%s/library/internal", MODUS_TESTS_FOLDER)
		modulus_coll := fmt.tprintf("modulus=%s/modulus", MODUS_TESTS_FOLDER)

		total_procs := 0
		total_checks := 0
		for pkg in packages {
			pkg_dir := fmt.tprintf("%s/%s", MODUS_TESTS_FOLDER, pkg)
			mod_name, procs := modus_collect_test_procs(pkg_dir) or_return
			if mod_name == "" || len(procs) == 0 {
				fmt.eprintfln("formula: no @(test) procedures found in %s", pkg_dir)
				return false
			}
			builder := strings.builder_make()
			fmt.sbprintf(&builder, "module %s\n\nimport _ft \"formula:testing\"\n\n_formula_run_host_tests :: proc() -> int {{\n\tstate: _ft.T\n", mod_name)
			for p in procs {
				fmt.sbprintf(&builder, "\t%s(&state)\n", p)
			}
			strings.write_string(&builder, "\tif state.failed != 0 do return -state.failed\n\treturn state.checks\n}\n")
			runner_path := fmt.tprintf("%s/_formula_host_test.fm", pkg_dir)
			if err := os.write_entire_file(runner_path, transmute([]byte)strings.to_string(builder)); err != nil {
				fmt.eprintfln("formula: cannot write %s: %v", runner_path, err)
				return false
			}
			defer os.remove(runner_path)

			expected_checks := -1
			Run_Spec :: struct {
				compiler: string,
				release:  bool,
			}
			specs := [3]Run_Spec{
				{"clang", false},
				{"chibicc", false},
				{"clang", true},
			}
			for spec in specs {
				cmd: [dynamic]string
				append(&cmd, compiler_path_for(spec.compiler))
				if spec.release {
					append(&cmd, "--release")
				}
				append(&cmd, "--collection", modus_coll, "--collection", internal_coll, "--collection", modulus_coll)
				append(&cmd, "--define", "TARGET_OS=Linux", "run", pkg_dir, "_formula_run_host_tests")
				state, out := command_to_file(cmd[:], "build/clang/modus-host-test.log") or_return
				trimmed := strings.trim_space(string(out))
				checks, parsed := strconv.parse_int(trimmed)
				if state.exit_code != 0 || !parsed || checks < 0 {
					fmt.eprintfln("formula: modus host test %s (%s release=%v) failed (exit=%d): %s", pkg, spec.compiler, spec.release, state.exit_code, trimmed)
					return false
				}
				if expected_checks < 0 {
					expected_checks = checks
				} else if checks != expected_checks {
					fmt.eprintfln("formula: modus host test %s check count mismatch: %d vs %d", pkg, checks, expected_checks)
					return false
				}
			}
			total_procs += len(procs)
			total_checks += expected_checks
		}
		fmt.printfln("modus_tests: %d packages, %d @(test) procedures, %d assertions PASSED (clang debug == chibicc debug == clang --release)",
			len(packages), total_procs, total_checks)
		return true
	}
}
