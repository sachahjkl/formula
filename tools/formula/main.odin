// The project tool: it checks the changelog fragments and the roadmap, builds
// the compiler with clang and with chibicc, runs the tests, times the
// benchmarks against C, Rust and Odin, and runs the EFI examples in QEMU on
// demand (efi-run). Run it from the
// root of the repository: odin run tools/formula -- <command>.
package formula_tool

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strconv"
import "core:strings"

USAGE :: "usage: formula check | build [--release] | test [--release] | sanitize | fuzz [--count N] [--seed S] [--sanitize] | package | release-changelog <version> <date> | selfhost | selfhost_test | self_tool | modus_tests | translate | measure | site | bench [--runs N] [--cycles] [name...] | efi-run"

// The entries of a folder in the order of their names, so each run does the same steps.
entries_sorted :: proc(folder: string) -> (entries: []os.File_Info, ok: bool) {
	error: os.Error
	entries, error = os.read_all_directory_by_path(folder, context.allocator)
	if error != nil {
		fmt.eprintfln("formula: cannot read the folder %s: %v", folder, error)
		return nil, false
	}
	slice.sort_by(entries, proc(a, b: os.File_Info) -> bool {return a.name < b.name})
	return entries, true
}

// bench takes, in place of --release, "--runs N" (the count of runs of each
// program), "--cycles" (user cycles in place of wall time) and the names of
// the benchmarks to run.
bench_main :: proc(arguments: []string) -> bool {
	options := Bench_Options{runs = BENCH_RUNS_DEFAULT}
	names: [dynamic]string
	valid := true
	for index := 0; index < len(arguments); index += 1 {
		argument := arguments[index]
		switch {
		case argument == "--runs" && index + 1 < len(arguments):
			index += 1
			count, count_ok := strconv.parse_int(arguments[index])
			valid = valid && count_ok && count > 0
			options.runs = count
		case argument == "--cycles":
			options.cycles = true
		case strings.has_prefix(argument, "-"):
			valid = false
		case:
			append(&names, argument)
		}
	}
	if !valid {
		fmt.eprintln(USAGE)
		os.exit(2)
	}
	options.names = names[:]
	return bench(options)
}

main :: proc() {
	if len(os.args) < 2 {
		fmt.eprintln(USAGE)
		os.exit(2)
	}
	command := os.args[1]
	if command == "bench" {
		os.exit(bench_main(os.args[2:]) ? 0 : 1)
	}
	if command == "fuzz" {
		os.exit(fuzz_main(os.args[2:]) ? 0 : 1)
	}
	if command == "release-changelog" {
		if len(os.args) != 4 {
			fmt.eprintln(USAGE)
			os.exit(2)
		}
		os.exit(release_changelog(os.args[2], os.args[3]) ? 0 : 1)
	}
	release := false
	for option in os.args[2:] {
		if option != "--release" || command == "check" || command == "sanitize" || command == "package" || command == "selfhost" || command == "selfhost_test" || command == "self_tool" || command == "modus_tests" || command == "translate" || command == "measure" || command == "site" || command == "efi-run" {
			fmt.eprintln(USAGE)
			os.exit(2)
		}
		release = true
	}
	ok: bool
	switch command {
	case "check":
		ok = check()
	case "build":
		ok = build(release)
	case "test":
		ok = test(release)
	case "sanitize":
		ok = sanitize()
	case "package":
		ok = package_release()
	case "selfhost", "selfhost_test":
		ok = selfhost_test()
	case "self_tool":
		ok = self_tool()
	case "modus_tests":
		ok = modus_host_tests()
	case "translate":
		ok = translate()
	case "measure":
		ok = measure()
	case "site":
		ok = site()
	case "efi-run":
		ok = efi_run()
	case:
		fmt.eprintln(USAGE)
		os.exit(2)
	}
	if !ok {
		os.exit(1)
	}
}
