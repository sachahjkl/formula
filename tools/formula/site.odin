package formula_tool

import "core:fmt"
import "core:os"
import "core:path/filepath"
import "core:strings"

SITE_SOURCE :: "site"
SITE_OUTPUT :: "build/site"

// The logo files that the site shows, from docs/, where the README finds them too.
@(rodata)
SITE_SHARED := [?]string{"docs/logo.svg", "docs/wordmark.svg"}

// The site for GitHub Pages: the files of site/ and the logo, in build/site.
// The site is plain HTML: no step changes a file, so a page is what its source says.
site :: proc() -> bool {
	site_copy_folder(SITE_SOURCE, SITE_OUTPUT) or_return
	for path in SITE_SHARED {
		site_copy_file(path, fmt.tprintf("%s/%s", SITE_OUTPUT, filepath.base(path))) or_return
	}
	fmt.printfln("formula: the site is in %s", SITE_OUTPUT)
	return true
}

site_copy_folder :: proc(from, to: string) -> bool {
	if error := os.make_directory_all(to); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create the folder %s: %v", to, error)
		return false
	}
	entries := entries_sorted(from) or_return
	for entry in entries {
		source := fmt.tprintf("%s/%s", from, entry.name)
		target := fmt.tprintf("%s/%s", to, entry.name)
		if entry.type == .Directory {
			site_copy_folder(source, target) or_return
		} else if !strings.has_prefix(entry.name, ".") {
			site_copy_file(source, target) or_return
		}
	}
	return true
}

site_copy_file :: proc(from, to: string) -> bool {
	data, error := os.read_entire_file(from, context.allocator)
	if error != nil {
		fmt.eprintfln("formula: cannot read %s: %v", from, error)
		return false
	}
	if write_error := os.write_entire_file(to, data); write_error != nil {
		fmt.eprintfln("formula: cannot write %s: %v", to, write_error)
		return false
	}
	return true
}
