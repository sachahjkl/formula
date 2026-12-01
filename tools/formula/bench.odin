package formula_tool

import "core:fmt"
import "core:os"
import "core:strconv"
import "core:strings"
import "core:time"

// The programs of benchmarks/: each folder holds <name>.fm with its build.fm,
// <name>.c, <name>.rs and <name>.odin.
Benchmark :: struct {
	name:  string,
	float: bool, // The result is a float: equal to 9 significant digits, not byte for byte.
}

BENCHMARKS := [?]Benchmark{{"sort", false}, {"nbody", true}, {"matmul", false}, {"hash", false}}

// C is first: it is the reference of the results and of the ratios.
Language :: enum {
	C,
	Rust,
	Odin,
	Formula,
	Formula_Run,
}

LANGUAGE_NAMES := [Language]string {
	.C           = "C",
	.Rust        = "Rust",
	.Odin        = "Odin",
	.Formula     = "formula",
	.Formula_Run = "formula run",
}

BENCH_RUNS_DEFAULT :: 5
BENCH_FOLDER :: "build/bench"
BENCH_COMPILER :: "build/clang-optimised/formula"

// The command that runs a benchmark in a language. formula run compiles the
// file in release mode and runs it in memory: the build program writes its
// executable with the code of the debug mode today (src/md/infrastructure/benchmarks.md).
bench_command :: proc(language: Language, name: string) -> []string {
	result: []string
	switch language {
	case .C, .Rust, .Odin, .Formula:
		folder := strings.to_lower(LANGUAGE_NAMES[language], context.temp_allocator)
		result = slice_of(fmt.tprintf("%s/%s/%s", BENCH_FOLDER, folder, name))
	case .Formula_Run:
		result = slice_of(BENCH_COMPILER, "--release", "run", fmt.tprintf("benchmarks/%s/%s.fm", name, name))
	}
	return result
}

slice_of :: proc(items: ..string) -> []string {
	result := make([]string, len(items))
	copy(result, items)
	return result
}

// Builds a benchmark in each language with the optimised flags of each.
bench_build :: proc(name: string, cc: string) -> bool {
	source := fmt.tprintf("benchmarks/%s/%s", name, name)
	run({BENCH_COMPILER, "--release", "--out", BENCH_FOLDER + "/formula", "build", fmt.tprintf("benchmarks/%s/build.fm", name)}) or_return
	run({cc, "-O2", "-march=x86-64", "-o", fmt.tprintf("%s/c/%s", BENCH_FOLDER, name), fmt.tprintf("%s.c", source), "-lm"}) or_return
	run({"rustc", "-C", "opt-level=3", "-C", "target-cpu=x86-64", "-o", fmt.tprintf("%s/rust/%s", BENCH_FOLDER, name), fmt.tprintf("%s.rs", source)}) or_return
	run({"odin", "build", fmt.tprintf("%s.odin", source), "-file", "-o:speed", fmt.tprintf("-out:%s/odin/%s", BENCH_FOLDER, name)}) or_return
	return true
}

// Runs a command once with its output in a file, and gives its wall time and
// the first line of its output. The time does not hold the read of the file.
bench_run :: proc(command: []string) -> (seconds: f64, line: string, ok: bool) {
	output_path := BENCH_FOLDER + "/output"
	file, create_error := os.create(output_path)
	if create_error != nil {
		fmt.eprintfln("formula: cannot create %s: %v", output_path, create_error)
		return
	}
	start := time.tick_now()
	process, start_error := os.process_start({command = command, stdout = file, stderr = file})
	os.close(file)
	if start_error != nil {
		fmt.eprintfln("formula: cannot run %s: %v", command[0], start_error)
		return
	}
	state, wait_error := os.process_wait(process)
	seconds = time.duration_seconds(time.tick_since(start))
	output, read_error := os.read_entire_file(output_path, context.allocator)
	if wait_error != nil || read_error != nil || !state.success || state.exit_code != 0 {
		fmt.eprintfln("formula: %s failed (exit code %d):\n%s", strings.join(command, " "), state.exit_code, string(output))
		return
	}
	line = strings.trim_space(string(output))
	if index := strings.index_byte(line, '\n'); index >= 0 {
		line = line[:index]
	}
	ok = true
	return
}

// Whether a result equals the result of C: byte for byte, or for a float
// equal when both are rounded to 9 significant digits.
bench_same :: proc(benchmark: Benchmark, result, reference: string) -> bool {
	same := result == reference
	if benchmark.float {
		a, a_ok := strconv.parse_f64(result)
		b, b_ok := strconv.parse_f64(reference)
		same = a_ok && b_ok && fmt.tprintf("%.8e", a) == fmt.tprintf("%.8e", b)
	}
	return same
}

// Builds each benchmark in each language, checks that their results are
// equal, runs each one runs times and writes the least wall time of each,
// with the ratio to C, as a Markdown table. Timing is opt-in: test does not run it.
bench :: proc(runs: int) -> bool {
	cc := os.get_env("BENCHMARK_CC", context.allocator)
	if cc == "" {
		fmt.eprintln("formula: BENCHMARK_CC names no C compiler: run bench in the dev shell (nix develop)")
		return false
	}
	sources := sources_collect() or_return
	compiler_build(.Clang, true, sources, "clang-optimised") or_return
	for language in Language {
		folder := fmt.tprintf("%s/%s", BENCH_FOLDER, strings.to_lower(LANGUAGE_NAMES[language], context.temp_allocator))
		if error := os.make_directory_all(folder); error != nil && error != .Exist {
			fmt.eprintfln("formula: cannot create the folder %s: %v", folder, error)
			return false
		}
	}

	table := strings.builder_make()
	fmt.sbprintf(&table, "Least wall time of %d runs, and its ratio to C.\n\n| Benchmark | Result |", runs)
	for language in Language do fmt.sbprintf(&table, " %s |", LANGUAGE_NAMES[language])
	strings.write_string(&table, "\n|---|---|")
	for _ in Language do strings.write_string(&table, "---:|")
	strings.write_string(&table, "\n")

	for benchmark in BENCHMARKS {
		bench_build(benchmark.name, cc) or_return
		least: [Language]f64
		reference: string
		for language in Language {
			command := bench_command(language, benchmark.name)
			for index in 0..<runs {
				seconds, line := bench_run(command) or_return
				if language == .C && index == 0 {
					reference = line
				} else if !bench_same(benchmark, line, reference) {
					fmt.eprintfln("formula: %s in %s gives %s, C gives %s", benchmark.name, LANGUAGE_NAMES[language], line, reference)
					return false
				}
				if index == 0 || seconds < least[language] {
					least[language] = seconds
				}
			}
		}
		fmt.sbprintf(&table, "| %s | %s |", benchmark.name, reference)
		for language in Language {
			fmt.sbprintf(&table, " %.3f s (%.2fx) |", least[language], least[language] / least[.C])
		}
		strings.write_string(&table, "\n")
	}

	text := strings.to_string(table)
	_, _ = os.write(os.stdout, transmute([]byte)text)
	results_path := BENCH_FOLDER + "/results.md"
	if error := os.write_entire_file(results_path, transmute([]byte)text); error != nil {
		fmt.eprintfln("formula: cannot write %s: %v", results_path, error)
		return false
	}
	return true
}
