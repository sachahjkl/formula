package formula_tool

import "core:fmt"
import "core:os"
import "core:path/filepath"
import "core:strings"

FORMULA_VERSION :: "0.1.0"

// Self-contained examples included in portable release archives (excludes
// examples/modus_boot and examples/first_module, which require a Modus checkout).
@(rodata)
RELEASE_EXAMPLES := [?]string{
	"assert",
	"bounds",
	"commands",
	"efi_hello",
	"hello",
	"linux_system",
	"stdlib_os",
	"visualiser",
	"windows_system",
}

// Copies a file preserving bytes, and marks executable on Unix when requested.
package_copy_file :: proc(from, to: string, executable := false) -> bool {
	data, read_err := os.read_entire_file(from, context.allocator)
	if read_err != nil {
		fmt.eprintfln("formula: cannot read %s: %v", from, read_err)
		return false
	}
	if err := os.make_directory_all(filepath.dir(to)); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create %s: %v", filepath.dir(to), err)
		return false
	}
	if write_err := os.write_entire_file(to, data); write_err != nil {
		fmt.eprintfln("formula: cannot write %s: %v", to, write_err)
		return false
	}
	when ODIN_OS != .Windows {
		if executable {
			if chmod_err := os.chmod(to, {.Read_User, .Write_User, .Execute_User, .Read_Group, .Execute_Group, .Read_Other, .Execute_Other}); chmod_err != nil {
				fmt.eprintfln("formula: cannot chmod +x %s: %v", to, chmod_err)
				return false
			}
		}
	}
	return true
}

// Recursively copies regular files from `from` into `to` in deterministic sorted order.
package_copy_tree :: proc(from, to: string) -> bool {
	if err := os.make_directory_all(to); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create %s: %v", to, err)
		return false
	}
	entries := entries_sorted(from) or_return
	for entry in entries {
		if strings.has_prefix(entry.name, ".") {
			continue
		}
		if entry.type == .Directory && entry.name == "build" {
			continue
		}
		src := fmt.tprintf("%s/%s", from, entry.name)
		dst := fmt.tprintf("%s/%s", to, entry.name)
		if entry.type == .Directory {
			package_copy_tree(src, dst) or_return
		} else if entry.type == .Regular {
			package_copy_file(src, dst) or_return
		}
	}
	return true
}

// Writes `<sha256>  <basename>\n` alongside `archive_path`.
package_write_sha256 :: proc(archive_path: string) -> (hex_digest: string, size_bytes: int, ok: bool) {
	data, err := os.read_entire_file(archive_path, context.allocator)
	if err != nil {
		fmt.eprintfln("formula: cannot read %s: %v", archive_path, err)
		return "", 0, false
	}
	digest := sha256_hex(data)
	line := fmt.tprintf("%s  %s\n", digest, filepath.base(archive_path))
	sha_path := fmt.tprintf("%s.sha256", archive_path)
	if write_err := os.write_entire_file(sha_path, transmute([]byte)line); write_err != nil {
		fmt.eprintfln("formula: cannot write %s: %v", sha_path, write_err)
		return "", 0, false
	}
	return digest, len(data), true
}

// Runs a command inside `working_dir` and returns exit code + captured stdout/stderr.
package_exec_in :: proc(command: []string, working_dir: string) -> (state: os.Process_State, out: []byte, err_out: []byte, ok: bool) {
	err: os.Error
	state, out, err_out, err = os.process_exec({
		command     = command,
		working_dir = working_dir,
	}, context.allocator)
	if err != nil {
		fmt.eprintfln("formula: cannot run %s: %v", strings.join(command, " "), err)
		return
	}
	ok = true
	return
}

// Day-1 Breaking Packaging Smoke Test: extracts the release archive into an
// empty temp directory outside the repository, clears FORMULA_ROOT, and proves
// the standalone binary finds `library/` beside itself and runs real programs.
package_smoke_test :: proc(archive_path, bundle_name: string) -> bool {
	abs_archive, abs_err := filepath.abs(archive_path, context.allocator)
	if abs_err != nil {
		fmt.eprintfln("formula: cannot resolve %s: %v", archive_path, abs_err)
		return false
	}
	tmp_base, tmp_err := os.temp_dir(context.allocator)
	if tmp_err != nil || tmp_base == "" {
		tmp_base = "/tmp"
	}
	smoke_root := fmt.tprintf("%s/formula-package-smoke-%s", strings.trim_right(tmp_base, "/\\"), FORMULA_VERSION)
	if os.exists(smoke_root) {
		_ = os.remove_all(smoke_root)
	}
	if err := os.make_directory_all(smoke_root); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create %s: %v", smoke_root, err)
		return false
	}
	defer _ = os.remove_all(smoke_root)

	// Extract the archive cleanly into smoke_root.
	when ODIN_OS == .Windows {
		extract_cmd := []string{"tar", "-xf", abs_archive, "-C", smoke_root}
	} else {
		extract_cmd := []string{"tar", "-xzf", abs_archive, "-C", smoke_root}
	}
	run(extract_cmd) or_return

	// Ensure FORMULA_ROOT is unset so library/ auto-discovery is genuinely tested.
	_ = os.unset_env("FORMULA_ROOT")

	extracted := fmt.tprintf("%s/%s", smoke_root, bundle_name)
	exe := fmt.tprintf("%s/%s", extracted, COMPILER_BINARY)

	// 1. Check `formula --version`.
	ver_st, ver_out, ver_err := package_exec_in({exe, "--version"}, smoke_root) or_return
	expected_ver := fmt.tprintf("formula %s\n", FORMULA_VERSION)
	got_ver, _ := strings.replace_all(string(ver_out), "\r\n", "\n")
	if ver_st.exit_code != 0 || got_ver != expected_ver {
		fmt.eprintfln("formula: smoke --version failed (exit=%d, stdout=%q, stderr=%q)", ver_st.exit_code, got_ver, string(ver_err))
		return false
	}

	// 2. Write a fresh test file outside the extracted folder importing stdlib packages
	//    and run it with `formula test` to prove portable `library/` auto-discovery.
	smoke_fm := fmt.tprintf("%s/stdlib_smoke.fm", smoke_root)
	smoke_src := `module smoke

import "formula:hash"
import "formula:memory"
import "formula:output"
import "formula:path"
import "formula:strings"
import "formula:temporal"

// run: verify() == 1
verify :: proc() -> int {
	backing: [1024]u8
	arena := memory.arena_make(backing[:])
	joined, ok := path.join(&arena, "a/b", "main.fm")
	if !ok || joined != "a/b/main.fm" do return 0
	if path.extension(joined) != ".fm" do return 0
	elapsed := temporal.monotonic_elapsed(temporal.Monotonic_Instant(100), temporal.Monotonic_Instant(100 + 5 * i64(temporal.MILLISECOND)))
	if temporal.to_milliseconds(elapsed) != 5 do return 0
	builder := strings.builder_make(&arena)
	if !output.append_float(&builder, 1.25, 2) do return 0
	if strings.builder_to_string(&builder) != "1.25" do return 0
	digest := hash.blake3_string("formula")
	if digest[0] == 0 && digest[1] == 0 do return 0
	return 1
}

#assert(#run verify() == 1)
`
	if err := os.write_entire_file(smoke_fm, transmute([]byte)smoke_src); err != nil {
		fmt.eprintfln("formula: cannot write %s: %v", smoke_fm, err)
		return false
	}
	std_st, std_out, std_err := package_exec_in({exe, "test", smoke_fm}, smoke_root) or_return
	if std_st.exit_code != 0 || !strings.contains(string(std_out), "1 of 1 test files pass") {
		fmt.eprintfln("formula: smoke stdlib test failed (exit=%d)\n%s\n%s", std_st.exit_code, string(std_out), string(std_err))
		return false
	}

	// 3. Cross-platform `formula:os` live `--impure` smoke test from bundled examples.
	os_tmp := fmt.tprintf("%s/os_roundtrip.tmp", smoke_root)
	os_example := fmt.tprintf("%s/examples/stdlib_os/build.fm", extracted)
	os_st, os_out, os_err := package_exec_in({exe, "build", "--impure", "--define", fmt.tprintf("TEMP_FILE=%s", os_tmp), os_example}, smoke_root) or_return
	if os_st.exit_code != 0 || !strings.contains(string(os_out), "stdlib os smoke ok") {
		fmt.eprintfln("formula: smoke stdlib_os failed (exit=%d)\n%s\n%s", os_st.exit_code, string(os_out), string(os_err))
		return false
	}

	// 4. Headless live compile-time visualiser from bundled examples.
	vis_dir := fmt.tprintf("%s/examples/visualiser", extracted)
	vis_st, vis_out, vis_err := package_exec_in({exe, "build", "--impure", "--define", "HEADLESS=1", "--define", "SLOW_MS=0", vis_dir}, smoke_root) or_return
	if vis_st.exit_code != 0 || !strings.contains(string(vis_out), "visualiser live headless ok") {
		fmt.eprintfln("formula: smoke visualiser failed (exit=%d)\n%s\n%s", vis_st.exit_code, string(vis_out), string(vis_err))
		return false
	}

	// 5. On Linux, also verify `examples/hello/hello.fm` runs cleanly in memory.
	when ODIN_OS != .Windows {
		hello_fm := fmt.tprintf("%s/examples/hello/hello.fm", extracted)
		hello_st, hello_out, hello_err := package_exec_in({exe, "run", hello_fm}, smoke_root) or_return
		if hello_st.exit_code != 0 || string(hello_out) != "hello from formula\n7\n" {
			fmt.eprintfln("formula: smoke hello.fm failed (exit=%d, stdout=%q, stderr=%q)", hello_st.exit_code, string(hello_out), string(hello_err))
			return false
		}
	}

	fmt.printfln("formula: standalone archive smoke test passed (%s)", filepath.base(archive_path))
	return true
}

// Builds the optimised release compiler, stages a portable self-contained
// archive with `library/`, `examples/`, `README.md`, and `LICENSE`, writes
// SHA-256 checksums, and runs the standalone extracted smoke test.
package_release :: proc() -> bool {
	sources := sources_collect() or_return
	compiler_build(.Clang, true, sources) or_return

	when ODIN_OS == .Windows {
		platform :: "windows-x64"
		ext :: "zip"
	} else {
		platform :: "linux-x64"
		ext :: "tar.gz"
	}

	dist_dir :: "build/dist"
	if os.exists(dist_dir) {
		if err := os.remove_all(dist_dir); err != nil {
			fmt.eprintfln("formula: cannot clean %s: %v", dist_dir, err)
			return false
		}
	}
	bundle_name := fmt.tprintf("formula-%s-%s", FORMULA_VERSION, platform)
	stage_dir := fmt.tprintf("%s/%s", dist_dir, bundle_name)
	if err := os.make_directory_all(stage_dir); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create %s: %v", stage_dir, err)
		return false
	}

	// Stage compiler binary, full library/, self-contained examples/, README.md, LICENSE.
	package_copy_file(compiler_path_for("clang"), fmt.tprintf("%s/%s", stage_dir, COMPILER_BINARY), true) or_return
	package_copy_tree("library", fmt.tprintf("%s/library", stage_dir)) or_return
	for ex in RELEASE_EXAMPLES {
		ex_src := fmt.tprintf("examples/%s", ex)
		if os.exists(ex_src) {
			package_copy_tree(ex_src, fmt.tprintf("%s/examples/%s", stage_dir, ex)) or_return
		}
	}
	package_copy_file("README.md", fmt.tprintf("%s/README.md", stage_dir)) or_return
	package_copy_file("LICENSE", fmt.tprintf("%s/LICENSE", stage_dir)) or_return

	versioned_archive := fmt.tprintf("%s/%s.%s", dist_dir, bundle_name, ext)
	stable_archive := fmt.tprintf("%s/formula-%s.%s", dist_dir, platform, ext)

	when ODIN_OS == .Windows {
		run({"tar", "-a", "-cf", versioned_archive, "-C", dist_dir, bundle_name}) or_return
	} else {
		run({"tar", "-czf", versioned_archive, "-C", dist_dir, bundle_name}) or_return
	}
	package_copy_file(versioned_archive, stable_archive) or_return

	digest, size_bytes := package_write_sha256(versioned_archive) or_return
	_, _ = package_write_sha256(stable_archive) or_return

	fmt.printfln("formula: packaged %s (%d bytes, sha256=%s)", versioned_archive, size_bytes, digest)
	return package_smoke_test(versioned_archive, bundle_name)
}

// Moves all validated fragments from `changelog.d/` into a new
// `## [<version>] - <date>` section in `CHANGELOG.md` and deletes the fragments.
release_changelog :: proc(version, date: string) -> bool {
	if !check() {
		return false
	}
	entries := entries_sorted("changelog.d") or_return
	buckets: [6][dynamic]string
	fragment_paths: [dynamic]string

	for entry in entries {
		if entry.name == "README.md" {
			continue
		}
		path := fmt.tprintf("changelog.d/%s", entry.name)
		raw, err := os.read_entire_file(path, context.allocator)
		if err != nil {
			fmt.eprintfln("formula: cannot read %s: %v", path, err)
			return false
		}
		text, _ := strings.replace_all(string(raw), "\r\n", "\n")
		trimmed := strings.trim_right(text, "\n")
		lines := strings.split(trimmed, "\n")
		type_name := strings.trim_prefix(lines[0], "type: ")
		body := strings.join(lines[2:], " ")
		cat_index := -1
		for t, idx in FRAGMENT_TYPES {
			if t == type_name {
				cat_index = idx
				break
			}
		}
		if cat_index < 0 {
			fmt.eprintfln("formula: unknown fragment type %q in %s", type_name, path)
			return false
		}
		append(&buckets[cat_index], body)
		append(&fragment_paths, path)
	}
	if len(fragment_paths) == 0 {
		fmt.eprintln("formula: changelog.d has no fragments to release")
		return false
	}

	existing_raw, read_err := os.read_entire_file("CHANGELOG.md", context.allocator)
	if read_err != nil {
		fmt.eprintfln("formula: cannot read CHANGELOG.md: %v", read_err)
		return false
	}
	existing := string(existing_raw)
	marker :: "## [Unreleased]"
	pos := strings.index(existing, marker)
	if pos < 0 {
		fmt.eprintln("formula: CHANGELOG.md is missing ## [Unreleased]")
		return false
	}
	insert_at := pos + len(marker)

	section := strings.builder_make()
	fmt.sbprintf(&section, "\n\n## [%s] - %s\n", version, date)
	for type_name, idx in FRAGMENT_TYPES {
		if len(buckets[idx]) == 0 {
			continue
		}
		fmt.sbprintf(&section, "\n### %s\n\n", type_name)
		for item in buckets[idx] {
			fmt.sbprintf(&section, "- %s\n", item)
		}
	}

	out := strings.builder_make()
	strings.write_string(&out, existing[:insert_at])
	strings.write_string(&out, strings.to_string(section))
	rest := strings.trim_left(existing[insert_at:], "\n")
	if len(rest) > 0 {
		strings.write_byte(&out, '\n')
		strings.write_string(&out, rest)
	}
	final_text := strings.to_string(out)
	if !strings.has_suffix(final_text, "\n") {
		final_text = fmt.tprintf("%s\n", final_text)
	}
	if err := os.write_entire_file("CHANGELOG.md", transmute([]byte)final_text); err != nil {
		fmt.eprintfln("formula: cannot write CHANGELOG.md: %v", err)
		return false
	}
	for path in fragment_paths {
		if err := os.remove(path); err != nil {
			fmt.eprintfln("formula: cannot remove %s: %v", path, err)
			return false
		}
	}
	fmt.printfln("formula: assembled CHANGELOG.md for %s (%d fragments)", version, len(fragment_paths))
	return true
}
