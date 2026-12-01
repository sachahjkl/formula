package formula_tool

import "core:fmt"
import "core:os"

// The folder of the translated tree, and the collection that a build of an
// example names: the translator writes src/library/modus of modus there.
MODUS_FOLDER :: "build/modus"
MODUS_COLLECTION :: "modus=build/modus/library/modus"

// translate builds the translator, then converts the source of modus that
// MODUS_SOURCE names (the pin of flake.nix, exported by the dev shell) into
// build/modus. The tree is a build product: it is written again from its
// source at each run, so no file of an older source stays.
translate :: proc() -> bool {
	source, found := os.lookup_env("MODUS_SOURCE", context.allocator)
	if !found || source == "" {
		fmt.eprintln("formula: MODUS_SOURCE names no source of modus: run the command in the dev shell (nix develop)")
		return false
	}
	if error := os.make_directory_all("build"); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create the folder build: %v", error)
		return false
	}
	run({"odin", "build", "tools/translate", "-out:build/translate"}) or_return
	if os.exists(MODUS_FOLDER) {
		if error := os.remove_all(MODUS_FOLDER); error != nil {
			fmt.eprintfln("formula: cannot remove %s: %v", MODUS_FOLDER, error)
			return false
		}
	}
	return run({"build/translate", "convert", source, MODUS_FOLDER})
}
