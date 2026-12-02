// module_run loads a module file of modus in this process with the loader
// code of modus (package modus:contract/module), calls its export entry and
// exits with its result. It runs the same file as the ELF wrapper of the
// module (src/md/infrastructure/outputs.md, "The first module"). Build it
// with -collection:modus=$MODUS_SOURCE/src/library/modus.
//
// usage: module_run <file.module>
package module_run

import "core:fmt"
import "core:os"
import "core:sys/linux"
import "modus:contract/blake3"
import module "modus:contract/module"

// fail prints the reason of a refusal and exits with 125: no export gives it
// in the tests, so the caller does not take a refusal for a result.
fail :: proc(path: string, format: string, args: ..any) -> ! {
	fmt.eprintf("module_run: %s: ", path)
	fmt.eprintfln(format, ..args)
	os.exit(125)
}

main :: proc() {
	if len(os.args) != 2 {
		fmt.eprintln("usage: module_run <file.module>")
		os.exit(2)
	}
	path := os.args[1]
	file, read_error := os.read_entire_file(path, context.allocator)
	if read_error != nil {
		fail(path, "cannot read the file: %v", read_error)
	}
	if error := module.validate(file); error != .None {
		fail(path, "validate: %v", error)
	}
	head, _ := module.header(file)
	// A module with imports needs the modules of modus that it names: this
	// host has none.
	if module.count(file, .Imports) > 1 {
		fail(path, "the module has %d imports; module_run binds none", module.count(file, .Imports) - 1)
	}

	address, map_error := linux.mmap(0, uint(head.memory_size), {.READ, .WRITE}, {.PRIVATE, .ANONYMOUS})
	if map_error != .NONE {
		fail(path, "cannot reserve %d bytes: %v", head.memory_size, map_error)
	}
	memory := ([^]u8)(address)[:head.memory_size]
	module.copy_segments(file, memory)
	if error := module.rebase(file, memory, uintptr(address)); error != .None {
		fail(path, "rebase: %v", error)
	}
	if error: module.Load_Error; !module.bind(file, memory, nil, &error) {
		fail(path, "bind: %v of import slot %d", error.stage, error.import_slot)
	}
	if !module.own_hash_write(file, memory, blake3.hash(file)) {
		fail(path, "the own-hash place is not in writable data")
	}
	if !module.record_stream_indexes_write(file, memory) {
		fail(path, "the place of a record stream is not in writable data")
	}
	for index in 1 ..< module.count(file, .Segments) {
		segment, _ := module.record(file, .Segments, index, module.Segment)
		protection: linux.Mem_Protection
		if .Read in segment.flags {protection += {.READ}}
		if .Write in segment.flags && .Read_Only_After_Load not_in segment.flags {protection += {.WRITE}}
		if .Execute in segment.flags {protection += {.EXEC}}
		if error := linux.mprotect(raw_data(memory[segment.memory_offset:]), uint(segment.memory_size), protection); error != .NONE {
			fail(path, "cannot protect segment %d: %v", index, error)
		}
	}

	if head.entry_export == 0 {
		fail(path, "the module has no entry export")
	}
	entry_address, found := module.export_address(file, uintptr(address), head.entry_export)
	if !found {
		fail(path, "the module has no valid entry export")
	}
	entry_offset := u64(entry_address - uintptr(address))
	entry_executable := false
	for index in 1 ..< module.count(file, .Segments) {
		segment, _ := module.record(file, .Segments, index, module.Segment)
		if .Execute in segment.flags && entry_offset >= segment.memory_offset && entry_offset < segment.memory_offset + segment.memory_size {
			entry_executable = true
		}
	}
	if !entry_executable {
		fail(path, "the entry export is not in an executable segment")
	}
	// The entry of formula is proc "contextless" () -> i64: on x86-64 it
	// takes nothing and gives its result in rax, as a proc "c" does.
	entry := cast(proc "c" () -> i64)rawptr(entry_address)
	result := entry()
	fmt.printfln("entry gave %d", result)
	os.exit(int(result))
}
