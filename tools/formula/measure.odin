package formula_tool

import "core:fmt"
import "core:os"
import "core:strings"

CORPUS_LINES :: 1_000_000
CORPUS_PATH :: "build/corpus.fm"

// A corpus of procedures in the forms that the compiler knows, with blank
// lines and comments, as in written code. The same bytes at each run.
corpus_write :: proc() -> bool {
	builder := strings.builder_make()
	strings.write_string(&builder, "module corpus\n")
	lines := 1
	for index := 0; lines < CORPUS_LINES; index += 1 {
		switch index % 3 {
		case 0:
			fmt.sbprintf(&builder, "\n// The sum of two values, %d.\nsum_%d :: proc(a, b: i64) -> i64 {{\n\treturn a + b\n}}\n", index, index)
			lines += 5
		case 1:
			fmt.sbprintf(&builder, "\nmix_%d :: proc(left, right, bias: int) -> int {{\n\treturn (left - right) * %d + -bias\n}}\n", index, index % 97 + 1)
			lines += 4
		case 2:
			fmt.sbprintf(&builder, "\nconstant_%d :: proc() -> u32 {{\n\treturn %d * 7 + 0x1_00\n}}\n", index, index % 1000)
			lines += 4
		}
	}
	if error := os.write_entire_file(CORPUS_PATH, transmute([]byte)strings.to_string(builder)); error != nil {
		fmt.eprintfln("formula: cannot write %s: %v", CORPUS_PATH, error)
		return false
	}
	return true
}

// The time of each phase of the compiler built with clang -O2, on the corpus.
measure :: proc() -> bool {
	build(true) or_return
	corpus_write() or_return
	output: []byte
	run({compiler_path_for("clang"), "measure", CORPUS_PATH}, &output) or_return
	_, _ = os.write(os.stdout, output)
	return true
}
