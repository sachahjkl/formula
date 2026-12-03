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

BENCHMARKS := [?]Benchmark {
	{"sort", false},
	{"nbody", true},
	{"matmul", false},
	{"hash", false},
	{"nqueens", false},
	{"trees", false},
	{"fannkuch", false},
	{"spectral", true},
	{"mandelbrot", false},
	{"sha256", false},
	{"words", false},
	{"knucleotide", false},
	{"bfs", false},
	{"interp", false},
	{"lz", false},
	{"regpressure", false},
	{"sroa_alias", false},
	{"cfg_dfa", false},
	{"bitpack", false},
	{"simd_scan", false},
	{"json_scan", false},
	{"chacha20", false},
	{"ecs_soa", false},
	{"expr_vm", false},
	{"ray_bvh", false},
	{"graph_dijkstra", false},
	{"bigint_mul", false},
}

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
// The processor of the runs under --cycles: one fixed processor, so that a
// run does not move between processors and their caches.
BENCH_PROCESSOR :: "2"

// What bench measures: the wall time of the process, or with --cycles the
// cycles of the processor in user mode, which other processes and the
// kernel of a loaded host do not add to.
Bench_Options :: struct {
	runs:   int,
	cycles: bool,
	names:  []string, // The benchmarks to run; empty runs each one.
}

// The command that runs a benchmark in a language. formula run compiles the
// file in release mode and runs it in memory.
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

bench_language_present :: proc(name: string, language: Language) -> bool {
	switch language {
	case .C, .Formula, .Formula_Run:
		return true
	case .Rust:
		return os.exists(fmt.tprintf("benchmarks/%s/%s.rs", name, name))
	case .Odin:
		return os.exists(fmt.tprintf("benchmarks/%s/%s.odin", name, name))
	}
	return false
}

// Builds a benchmark in each available language with the optimised flags of each.
bench_build :: proc(name: string, cc: string) -> bool {
	source := fmt.tprintf("benchmarks/%s/%s", name, name)
	run({BENCH_COMPILER, "--release", "--out", BENCH_FOLDER + "/formula", "build", fmt.tprintf("benchmarks/%s/build.fm", name)}) or_return
	run({cc, "-O3", "-march=x86-64", "-o", fmt.tprintf("%s/c/%s", BENCH_FOLDER, name), fmt.tprintf("%s.c", source), "-lm"}) or_return
	if bench_language_present(name, .Rust) {
		run({"rustc", "--edition", "2021", "-C", "opt-level=3", "-C", "target-cpu=x86-64", "-o", fmt.tprintf("%s/rust/%s", BENCH_FOLDER, name), fmt.tprintf("%s.rs", source)}) or_return
	}
	if bench_language_present(name, .Odin) {
		run({"odin", "build", fmt.tprintf("%s.odin", source), "-file", "-o:speed", fmt.tprintf("-out:%s/odin/%s", BENCH_FOLDER, name)}) or_return
	}
	return true
}

// Selects the pinned processor for --cycles: BENCH_PROCESSOR if available,
// otherwise processor 0 so 1- and 2-core machines work too.
bench_processor :: proc() -> string {
	state, _, _, error := os.process_exec({command = {"taskset", "-c", BENCH_PROCESSOR, "true"}}, context.allocator)
	if error == nil && state.success && state.exit_code == 0 {
		return BENCH_PROCESSOR
	}
	return "0"
}

// Runs a command once with its output in a file, and gives its cost and the
// first line of its output. The cost is the wall time in seconds, or with
// cycles the user cycles that perf stat counts, on one processor. The cost
// does not hold the read of the file.
bench_run :: proc(command: []string, cycles: bool, processor: string) -> (cost: f64, line: string, ok: bool) {
	output_path := BENCH_FOLDER + "/output"
	stat_path := BENCH_FOLDER + "/stat"
	file, create_error := os.create(output_path)
	if create_error != nil {
		fmt.eprintfln("formula: cannot create %s: %v", output_path, create_error)
		return
	}
	full := command
	if cycles {
		prefix := []string{"taskset", "-c", processor, "perf", "stat", "-x", ",", "-e", "cycles:u", "-o", stat_path, "--"}
		full = make([]string, len(prefix) + len(command))
		copy(full, prefix)
		copy(full[len(prefix):], command)
	}
	start := time.tick_now()
	process, start_error := os.process_start({command = full, stdout = file, stderr = file})
	os.close(file)
	if start_error != nil {
		fmt.eprintfln("formula: cannot run %s: %v", full[0], start_error)
		return
	}
	state, wait_error := os.process_wait(process)
	cost = time.duration_seconds(time.tick_since(start))
	output, read_error := os.read_entire_file(output_path, context.allocator)
	if wait_error != nil || read_error != nil || !state.success || state.exit_code != 0 {
		fmt.eprintfln("formula: %s failed (exit code %d):\n%s", strings.join(full, " "), state.exit_code, string(output))
		return
	}
	line = strings.trim_space(string(output))
	if index := strings.index_byte(line, '\n'); index >= 0 {
		line = line[:index]
	}
	if cycles {
		cost = bench_cycles_read(stat_path) or_return
	}
	ok = true
	return
}

// The count of the first counted line of perf stat -x , that names an event:
// the count is its first field. On hybrid CPUs one PMU reports "<not counted>"
// while the active PMU reports the count.
bench_cycles_read :: proc(path: string) -> (count: f64, ok: bool) {
	bytes, error := os.read_entire_file(path, context.allocator)
	if error != nil {
		fmt.eprintfln("formula: cannot read %s: %v", path, error)
		return
	}
	text := string(bytes)
	first_error := ""
	for line in strings.split_lines_iterator(&text) {
		if line == "" || strings.has_prefix(line, "#") do continue
		field := line
		if index := strings.index_byte(line, ','); index >= 0 do field = line[:index]
		value, value_ok := strconv.parse_u64(field)
		if value_ok {
			return f64(value), true
		}
		if first_error == "" do first_error = line
	}
	if first_error != "" {
		fmt.eprintfln("formula: perf stat counts no user cycles: %s", first_error)
		return
	}
	fmt.eprintfln("formula: perf stat wrote no count in %s", path)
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

bench_selected :: proc(options: Bench_Options, name: string) -> bool {
	selected := len(options.names) == 0
	for wanted in options.names {
		if wanted == name do selected = true
	}
	return selected
}

// Builds each benchmark in each language, checks that their results are
// equal, runs each one options.runs times and writes the least cost of each,
// with the ratio to C, as a Markdown table. Timing is opt-in: test does not run it.
bench :: proc(options: Bench_Options) -> bool {
	cc := os.get_env("BENCHMARK_CC", context.allocator)
	if cc == "" {
		fmt.eprintln("formula: BENCHMARK_CC names no C compiler: run bench in the dev shell (nix develop)")
		return false
	}
	for name in options.names {
		known := false
		for benchmark in BENCHMARKS {
			if benchmark.name == name do known = true
		}
		if !known {
			fmt.eprintfln("formula: no benchmark has the name %s", name)
			return false
		}
	}
	processor := ""
	if options.cycles {
		// perf stat refuses a counter when the kernel forbids it
		// (perf_event_paranoid above 2), and the run of bench_run says so.
		run({"perf", "--version"}) or_return
		run({"taskset", "--version"}) or_return
		processor = bench_processor()
	}
	sources := sources_collect() or_return
	compiler_build(.Clang, true, sources, "clang-optimised") or_return
	for language in Language {
		if language == .Formula_Run do continue
		folder := fmt.tprintf("%s/%s", BENCH_FOLDER, strings.to_lower(LANGUAGE_NAMES[language], context.temp_allocator))
		if error := os.make_directory_all(folder); error != nil && error != .Exist {
			fmt.eprintfln("formula: cannot create the folder %s: %v", folder, error)
			return false
		}
	}

	table := strings.builder_make()
	if options.cycles {
		fmt.sbprintf(&table, "Least user cycles of %d runs on processor %s (perf stat -e cycles:u), in millions, and the ratio to C.\n\n", options.runs, processor)
	} else {
		fmt.sbprintf(&table, "Least wall time of %d runs, and its ratio to C.\n\n", options.runs)
	}
	strings.write_string(&table, "| Benchmark | Result |")
	for language in Language do fmt.sbprintf(&table, " %s |", LANGUAGE_NAMES[language])
	strings.write_string(&table, "\n|---|---|")
	for _ in Language do strings.write_string(&table, "---:|")
	strings.write_string(&table, "\n")

	for benchmark in BENCHMARKS {
		if !bench_selected(options, benchmark.name) do continue
		bench_build(benchmark.name, cc) or_return
		least: [Language]f64
		present: [Language]bool
		reference: string
		for language in Language {
			if !bench_language_present(benchmark.name, language) {
				continue
			}
			present[language] = true
			command := bench_command(language, benchmark.name)
			for index in 0..<options.runs {
				cost, line := bench_run(command, options.cycles, processor) or_return
				if language == .C && index == 0 {
					reference = line
				} else if !bench_same(benchmark, line, reference) {
					fmt.eprintfln("formula: %s in %s gives %s, C gives %s", benchmark.name, LANGUAGE_NAMES[language], line, reference)
					return false
				}
				if index == 0 || cost < least[language] {
					least[language] = cost
				}
			}
		}
		fmt.sbprintf(&table, "| %s | %s |", benchmark.name, reference)
		for language in Language {
			if !present[language] {
				strings.write_string(&table, " — |")
			} else if options.cycles {
				fmt.sbprintf(&table, " %.0f (%.2fx) |", least[language] / 1e6, least[language] / least[.C])
			} else {
				fmt.sbprintf(&table, " %.3f s (%.2fx) |", least[language], least[language] / least[.C])
			}
		}
		strings.write_string(&table, "\n")
	}
	strings.write_string(&table, "\nA benchmark measures programs, not languages: another program in the same language, or another version of a compiler, gives other numbers.\n")

	text := strings.to_string(table)
	_, _ = os.write(os.stdout, transmute([]byte)text)
	results_path := BENCH_FOLDER + "/results.md"
	if error := os.write_entire_file(results_path, transmute([]byte)text); error != nil {
		fmt.eprintfln("formula: cannot write %s: %v", results_path, error)
		return false
	}
	return true
}
