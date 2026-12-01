// The project tool: it checks the changelog fragments and the roadmap, builds
// the compiler with clang and with chibicc, and runs the tests. Run it from the
// root of the repository: odin run tools/formula -- <command>.
package formula_tool

import "core:fmt"
import "core:os"
import "core:slice"

USAGE :: "usage: formula check | build [--release] | test [--release] | translate | measure | site"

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

main :: proc() {
	if len(os.args) < 2 {
		fmt.eprintln(USAGE)
		os.exit(2)
	}
	command := os.args[1]
	release := false
	for option in os.args[2:] {
		if option != "--release" || command == "check" || command == "translate" || command == "measure" || command == "site" {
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
	case "translate":
		ok = translate()
	case "measure":
		ok = measure()
	case "site":
		ok = site()
	case:
		fmt.eprintln(USAGE)
		os.exit(2)
	}
	if !ok {
		os.exit(1)
	}
}
