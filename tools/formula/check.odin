package formula_tool

import "core:fmt"
import "core:os"
import "core:strings"

FRAGMENT_TYPES :: []string{"Added", "Changed", "Deprecated", "Removed", "Fixed", "Security"}
SUBJECT_SIZE_MAX :: 48
ROADMAP_SECTIONS := [?]string{"## Now", "## Next", "## Later", "## Maybe"}
// The sections before this index must be present.
ROADMAP_SECTIONS_REQUIRED :: 3

fault_count: int

fault :: proc(file: string, line: int, format: string, args: ..any) {
	fmt.eprintf("formula: %s:%d: ", file, line)
	fmt.eprintfln(format, ..args)
	fault_count += 1
}

file_read :: proc(path: string) -> (text: string, ok: bool) {
	data, error := os.read_entire_file(path, context.allocator)
	if error != nil {
		fault(path, 1, "cannot read the file: %v", error)
		return "", false
	}
	return string(data), true
}

// The format of changelog.d/README.md and of ROADMAP.md.
check :: proc() -> bool {
	entries, ok := entries_sorted("changelog.d")
	if !ok {
		return false
	}
	for entry in entries {
		if entry.name == "README.md" {
			continue
		}
		path := fmt.tprintf("changelog.d/%s", entry.name)
		if entry.type != .Regular {
			fault(path, 1, "a fragment must be a regular file")
			continue
		}
		fragment_name_check(path, entry.name)
		if text, read := file_read(path); read {
			fragment_text_check(path, text)
		}
	}
	if text, read := file_read("ROADMAP.md"); read {
		roadmap_check("ROADMAP.md", text)
	}
	return fault_count == 0
}

is_digit :: proc(c: byte) -> bool {
	return '0' <= c && c <= '9'
}

// <yyyymmdd-hhmmss>-<subject>.md
fragment_name_check :: proc(path: string, name: string) {
	prefix_size :: len("yyyymmdd-hhmmss-")
	well_formed := len(name) > prefix_size + len(".md") && strings.has_suffix(name, ".md")
	for i in 0 ..< prefix_size {
		if !well_formed {
			break
		}
		if i == 8 || i == 15 {
			well_formed = name[i] == '-'
		} else {
			well_formed = is_digit(name[i])
		}
	}
	if !well_formed {
		fault(path, 1, "the name is not <yyyymmdd-hhmmss>-<subject>.md")
		return
	}
	subject := name[prefix_size:len(name) - len(".md")]
	if len(subject) > SUBJECT_SIZE_MAX {
		fault(path, 1, "the subject has %d bytes; the limit is %d", len(subject), SUBJECT_SIZE_MAX)
	}
	for i in 0 ..< len(subject) {
		c := subject[i]
		if !(('a' <= c && c <= 'z') || is_digit(c) || c == '-') {
			fault(path, 1, "the subject has a byte outside a-z, 0-9 and -")
			break
		}
	}
}

fragment_text_check :: proc(path: string, raw_text: string) {
	text, _ := strings.replace_all(raw_text, "\r\n", "\n")
	trimmed := strings.trim_right(text, "\n")
	lines := strings.split(trimmed, "\n")
	if !strings.has_suffix(text, "\n") {
		fault(path, len(lines), "the file does not end with a newline")
	} else if len(text) - len(trimmed) > 1 {
		fault(path, len(lines) + 1, "the file ends with an empty line")
	}
	for line, i in lines {
		if strings.contains_rune(line, '\t') {
			fault(path, i + 1, "the line has a tab")
		}
		if strings.has_prefix(line, " ") || strings.has_suffix(line, " ") {
			fault(path, i + 1, "the line starts or ends with a space")
		}
	}
	type, has_type := strings.substring_from(lines[0], len("type: "))
	if !strings.has_prefix(lines[0], "type: ") || !has_type || !slice_contains(FRAGMENT_TYPES, type) {
		fault(path, 1, "line 1 is not type: <Added|Changed|Deprecated|Removed|Fixed|Security>")
	}
	if len(lines) < 3 {
		fault(path, len(lines), "the fragment has no entry after line 2")
		return
	}
	if lines[1] != "" {
		fault(path, 2, "line 2 is not empty")
	}
	if !strings.has_prefix(lines[2], "**") {
		fault(path, 3, "the entry does not start with a bold summary")
	}
	for line, i in lines[2:] {
		number := i + 3
		switch {
		case line == "":
			fault(path, number, "the entry has an empty line; it must be one paragraph")
		case strings.has_prefix(line, "#"):
			fault(path, number, "the entry has a heading")
		case strings.has_prefix(line, "- "):
			fault(path, number, "the entry has a list item")
		}
	}
}

slice_contains :: proc(values: []string, value: string) -> bool {
	for v in values {
		if v == value {
			return true
		}
	}
	return false
}

roadmap_check :: proc(path: string, text: string) {
	lines := strings.split_lines(text)
	if lines[0] != "# Roadmap" {
		fault(path, 1, "the title is not # Roadmap")
	}
	next := 0
	for line, i in lines[1:] {
		number := i + 2
		switch {
		case strings.has_prefix(line, "#"):
			if next < len(ROADMAP_SECTIONS) && line == ROADMAP_SECTIONS[next] {
				next += 1
			} else {
				fault(path, number, "the heading is not the next section; the sections are ## Now, ## Next, ## Later, then an optional ## Maybe")
			}
		case line == "":
		case next == 0:
			if strings.has_prefix(line, "- ") {
				fault(path, number, "a list item before ## Now")
			}
		case !strings.has_prefix(line, "- **"):
			fault(path, number, "the line is not an entry of the form - **summary**: text")
		}
	}
	if next < ROADMAP_SECTIONS_REQUIRED {
		fault(path, len(lines), "the section %s is missing", ROADMAP_SECTIONS[next])
	}
}
