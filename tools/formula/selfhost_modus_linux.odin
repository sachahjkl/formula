package formula_tool

import "core:fmt"
import "core:mem"
import "core:sys/linux"

// Structurally validates a Modus v9 `.module` binary emitted by `stage2 --target modus`,
// then loads it into an arbitrary `mmap` region, applies its RELR rebase table, enforces
// W^X `mprotect` permissions (RX / RO after Read_Only_After_Load / RW), resolves exported
// procedures by name from `Exports`/`Functions`/`Strings`, and executes them live.
selfhost_modus_module_check :: proc(bytes: []byte) -> (export_count: int, rebase_count: int, ok: bool) {
	if len(bytes) < 48 {
		fmt.eprintln("formula: selfhost .module is shorter than 48-byte Header")
		return 0, 0, false
	}
	if string(bytes[0:8]) != "MODULE\x00\x00" {
		fmt.eprintfln("formula: selfhost .module has invalid magic %q", string(bytes[0:8]))
		return 0, 0, false
	}
	version := read_u32(bytes, 8)
	header_size := read_u32(bytes, 12)
	must_understand := read_u64(bytes, 16)
	machine := read_u32(bytes, 24)
	table_count := read_u32(bytes, 28)
	memory_size := read_u64(bytes, 32)
	entry_export := read_u32(bytes, 40)
	category := bytes[44]
	processes := bytes[45]
	subjects := read_u16(bytes, 46)

	if version != 9 || header_size != 48 || must_understand != 0 || machine != 1 || table_count != 20 {
		fmt.eprintfln("formula: selfhost .module header mismatch (ver=%d hdr=%d feat=%d mach=%d tbls=%d)",
			version, header_size, must_understand, machine, table_count)
		return 0, 0, false
	}
	if memory_size == 0 || memory_size % 4096 != 0 || category > 7 || processes > 1 || subjects != 0 {
		fmt.eprintfln("formula: selfhost .module memory_size/category/processes invalid (mem=%d cat=%d proc=%d)",
			memory_size, category, processes)
		return 0, 0, false
	}

	Table_Dir :: struct {
		offset:      u64,
		count:       u32,
		record_size: u32,
	}
	if header_size + table_count * 16 > len(bytes) {
		fmt.eprintln("formula: selfhost .module table directory runs past EOF")
		return 0, 0, false
	}
	dirs: [20]Table_Dir
	for ti in 0 ..< 20 {
		at := header_size + ti * 16
		dirs[ti] = Table_Dir{
			offset      = read_u64(bytes, at + 0),
			count       = u32(read_u32(bytes, at + 8)),
			record_size = u32(read_u32(bytes, at + 12)),
		}
		tbl_bytes := u64(dirs[ti].count) * u64(dirs[ti].record_size)
		if dirs[ti].offset > u64(len(bytes)) || tbl_bytes > u64(len(bytes)) - dirs[ti].offset {
			fmt.eprintfln("formula: selfhost .module table %d out of bounds", ti)
			return 0, 0, false
		}
		if dirs[ti].count != 0 && dirs[ti].record_size == 0 {
			fmt.eprintfln("formula: selfhost .module table %d has zero record_size", ti)
			return 0, 0, false
		}
	}

	// Validate core table record sizes matching Modus v9 contract.
	if dirs[1].count < 2 || dirs[1].record_size != 40 || // Segments
	   dirs[4].count < 2 || dirs[4].record_size != 16 || // Exports
	   dirs[6].count != dirs[4].count || dirs[6].record_size != 180 || // Functions
	   dirs[7].count < 1 || dirs[7].record_size != 1 || bytes[dirs[7].offset] != 0 || // Strings
	   dirs[8].count != 2 || dirs[8].record_size != 16 || // Documentation
	   (dirs[5].count != 0 && dirs[5].record_size != 8) { // Rebases
		fmt.eprintln("formula: selfhost .module core table sizes do not match Modus v9 contract")
		return 0, 0, false
	}
	if entry_export == 0 || u32(entry_export) >= dirs[4].count {
		fmt.eprintfln("formula: selfhost .module entry_export %d out of bounds (exports=%d)", entry_export, dirs[4].count - 1)
		return 0, 0, false
	}
	if dirs[11].count != 2 || dirs[11].record_size != 40 {
		fmt.eprintln("formula: selfhost .module with entry_export is missing valid Floor table")
		return 0, 0, false
	}
	floor_at := int(dirs[11].offset) + 40
	floor_pages := read_u64(bytes, floor_at + 0)
	floor_procs := read_u64(bytes, floor_at + 8)
	floor_threads := read_u64(bytes, floor_at + 16)
	if floor_pages < memory_size / 4096 + 16 || floor_procs < 1 || floor_threads < 1 {
		fmt.eprintln("formula: selfhost .module Floor record values are invalid")
		return 0, 0, false
	}

	// Parse & validate all segments (alignment, bounds, non-overlap, W^X).
	Mod_Seg :: struct {
		file_off: u64,
		file_sz:  u64,
		mem_off:  u64,
		mem_sz:   u64,
		flags:    u32,
	}
	seg_count := int(dirs[1].count) - 1
	segs := make([]Mod_Seg, seg_count)
	defer delete(segs)
	prev_end := u64(0)
	for si in 0 ..< seg_count {
		at := int(dirs[1].offset) + (si + 1) * 40
		s := Mod_Seg{
			file_off = read_u64(bytes, at + 0),
			file_sz  = read_u64(bytes, at + 8),
			mem_off  = read_u64(bytes, at + 16),
			mem_sz   = read_u64(bytes, at + 24),
			flags    = u32(read_u32(bytes, at + 32)),
		}
		if s.mem_off % 4096 != 0 || s.mem_sz % 4096 != 0 || s.file_off % 4096 != 0 ||
		   s.file_sz > s.mem_sz || s.file_off + s.file_sz > u64(len(bytes)) ||
		   s.mem_off + s.mem_sz > memory_size || (si > 0 && s.mem_off < prev_end) {
			fmt.eprintfln("formula: selfhost .module segment %d has invalid bounds/alignment", si + 1)
			return 0, 0, false
		}
		// W^X: Execute must never combine with Write (2) or Read_Only_After_Load (8).
		if (s.flags & 4) != 0 && (s.flags & (2 | 8)) != 0 {
			fmt.eprintfln("formula: selfhost .module segment %d violates W^X (flags=0x%x)", si + 1, s.flags)
			return 0, 0, false
		}
		segs[si] = s
		prev_end = s.mem_off + s.mem_sz
	}

	// Decode and validate RELR rebase locations (must all be 8B-aligned in writable non-exec segments).
	rebases: [dynamic]u64
	defer delete(rebases)
	relr_cursor := u64(0)
	for wi in u32(0) ..< dirs[5].count {
		word := read_u64(bytes, int(dirs[5].offset) + int(wi) * 8)
		if (word & 1) == 0 {
			append(&rebases, word)
			relr_cursor = word + 8
		} else {
			for bit in u64(1) ..= 63 {
				if ((word >> bit) & 1) != 0 {
					append(&rebases, relr_cursor + 8 * (bit - 1))
				}
			}
			relr_cursor += 8 * 63
		}
	}
	for off, ridx in rebases {
		if off % 8 != 0 || (ridx > 0 && off <= rebases[ridx - 1]) {
			fmt.eprintfln("formula: selfhost .module RELR rebase 0x%x is unaligned or out of order", off)
			return 0, 0, false
		}
		in_writable := false
		for s in segs {
			if off >= s.mem_off && off - s.mem_off + 8 <= s.mem_sz {
				in_writable = (s.flags & 2) != 0 && (s.flags & 4) == 0
				break
			}
		}
		if !in_writable {
			fmt.eprintfln("formula: selfhost .module RELR rebase 0x%x is not inside a writable non-exec segment", off)
			return 0, 0, false
		}
	}
	if len(rebases) != 12 {
		fmt.eprintfln("formula: selfhost .module expected 12 RELR rebases for MONTH_NAMES, got %d", len(rebases))
		return 0, 0, false
	}

	// Parse exports + function names and verify code offsets lie inside an Execute segment.
	exp_count := int(dirs[4].count) - 1
	exp_offsets := make(map[string]u64)
	defer delete(exp_offsets)
	str_off := int(dirs[7].offset)
	str_len := int(dirs[7].count)

	for ei in 1 ..= exp_count {
		e_at := int(dirs[4].offset) + ei * 16
		code_off := read_u64(bytes, e_at + 0)
		fn_idx := read_u32(bytes, e_at + 8)
		if fn_idx != ei {
			fmt.eprintfln("formula: selfhost .module export %d function index mismatch (%d)", ei, fn_idx)
			return 0, 0, false
		}
		in_exec := false
		for s in segs {
			if (s.flags & 4) != 0 && code_off >= s.mem_off && code_off - s.mem_off < s.mem_sz {
				in_exec = true
				break
			}
		}
		if !in_exec {
			fmt.eprintfln("formula: selfhost .module export %d code_offset 0x%x outside Execute segment", ei, code_off)
			return 0, 0, false
		}
		f_at := int(dirs[6].offset) + fn_idx * 180
		n_off := read_u32(bytes, f_at + 0)
		n_cnt := read_u32(bytes, f_at + 4)
		p_cnt := bytes[f_at + 64]
		if n_off + n_cnt > str_len || p_cnt > 12 {
			fmt.eprintfln("formula: selfhost .module function %d name/param bounds invalid", ei)
			return 0, 0, false
		}
		fname := string(bytes[str_off + n_off : str_off + n_off + n_cnt])
		exp_offsets[fname] = code_off
	}

	// Map module into memory, copy segments, apply RELR rebases, enforce W^X mprotect, and execute live!
	raw_ptr, mmap_err := linux.mmap(0, uint(memory_size), {.READ, .WRITE}, {.PRIVATE, .ANONYMOUS}, -1, 0)
	if mmap_err != .NONE || raw_ptr == nil {
		fmt.eprintfln("formula: selfhost .module mmap(%d) failed: %v", memory_size, mmap_err)
		return 0, 0, false
	}
	defer linux.munmap(raw_ptr, uint(memory_size))

	base := uintptr(raw_ptr)
	for s in segs {
		if s.file_sz > 0 {
			mem.copy(rawptr(base + uintptr(s.mem_off)), raw_data(bytes[s.file_off:]), int(s.file_sz))
		}
	}
	for off in rebases {
		slot := (^u64)(base + uintptr(off))
		slot^ += u64(base)
	}
	for s in segs {
		prot := linux.Mem_Protection{}
		if (s.flags & 1) != 0 do prot += {.READ}
		if (s.flags & 4) != 0 do prot += {.EXEC}
		// Modus Read_Only_After_Load (bit 3): loader removes Write after rebasing.
		if (s.flags & 2) != 0 && (s.flags & 8) == 0 do prot += {.WRITE}
		if mp_err := linux.mprotect(rawptr(base + uintptr(s.mem_off)), uint(s.mem_sz), prot); mp_err != .NONE {
			fmt.eprintfln("formula: selfhost .module mprotect failed: %v", mp_err)
			return 0, 0, false
		}
	}

	// Execute every exported procedure via SysV x86-64 ABI!
	Fn0 :: #type proc "c" () -> i64
	Fn1 :: #type proc "c" (i64) -> i64
	Fn2 :: #type proc "c" (i64, i64) -> i64
	Fn3 :: #type proc "c" (i64, i64, i64) -> i64

	leap_off, has_leap := exp_offsets["calendar_is_leap_year"]
	dim_off, has_dim := exp_offsets["calendar_days_in_month"]
	epoch_off, has_epoch := exp_offsets["calendar_date_to_epoch_days"]
	mname_off, has_mname := exp_offsets["calendar_month_name_signature"]
	fdiv_off, has_fdiv := exp_offsets["math_floor_div"]
	bump_off, has_bump := exp_offsets["counter_bump"]
	entry_off, has_entry := exp_offsets["entry"]
	if !has_leap || !has_dim || !has_epoch || !has_mname || !has_fdiv || !has_bump || !has_entry {
		fmt.eprintln("formula: selfhost .module is missing one or more expected @(export) procedures")
		return 0, 0, false
	}

	fn_leap  := transmute(Fn1)(base + uintptr(leap_off))
	fn_dim   := transmute(Fn2)(base + uintptr(dim_off))
	fn_epoch := transmute(Fn3)(base + uintptr(epoch_off))
	fn_mname := transmute(Fn1)(base + uintptr(mname_off))
	fn_fdiv  := transmute(Fn2)(base + uintptr(fdiv_off))
	fn_bump  := transmute(Fn1)(base + uintptr(bump_off))
	fn_entry := transmute(Fn0)(base + uintptr(entry_off))

	if fn_leap(2024) != 1 || fn_leap(1900) != 0 || fn_leap(2000) != 1 || fn_leap(2025) != 0 {
		fmt.eprintln("formula: selfhost .module live call calendar_is_leap_year returned wrong result")
		return 0, 0, false
	}
	if fn_dim(2024, 2) != 29 || fn_dim(2025, 2) != 28 || fn_dim(2025, 12) != 31 || fn_dim(2025, 13) != 0 {
		fmt.eprintln("formula: selfhost .module live call calendar_days_in_month returned wrong result")
		return 0, 0, false
	}
	if fn_epoch(1970, 1, 1) != 0 || fn_epoch(2024, 2, 29) != 19782 || fn_epoch(2025, 2, 29) != -1 {
		fmt.eprintln("formula: selfhost .module live call calendar_date_to_epoch_days returned wrong result")
		return 0, 0, false
	}
	if fn_mname(2) != 8070 || fn_mname(12) != 8068 {
		fmt.eprintln("formula: selfhost .module live call calendar_month_name_signature failed (RELR rebase check)")
		return 0, 0, false
	}
	if fn_fdiv(-7, 3) != -3 || fn_fdiv(7, 3) != 2 || fn_fdiv(-6, 3) != -2 {
		fmt.eprintln("formula: selfhost .module live call math_floor_div returned wrong result")
		return 0, 0, false
	}
	if fn_entry() != 42 {
		fmt.eprintln("formula: selfhost .module live call entry() did not return 42")
		return 0, 0, false
	}
	if fn_bump(8) != 50 {
		fmt.eprintln("formula: selfhost .module live call counter_bump(8) did not return 50")
		return 0, 0, false
	}

	return exp_count, len(rebases), true
}
