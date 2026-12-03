package formula_tool

import "core:fmt"
import "core:os"
import "core:strings"

// Compiles the pure-Formula project tool (`tools/formula_fm/`) into `build/formula_fm`
// (Linux ELF64) and `build/formula_fm.exe` (Windows PE32+), verifies dual-compiler
// determinism on Linux, PE32+ header integrity, positive `check`/`modules`/`docs`/
// `site`/`test`/`build`/`help` execution, and negative diagnostics on malformed
// repository files.
self_tool :: proc() -> bool {
	if !os.exists(compiler_path_for("clang")) {
		sources := sources_collect() or_return
		compiler_build(.Clang, false, sources) or_return
	}
	when ODIN_OS != .Windows {
		if !os.exists(compiler_path_for("chibicc")) {
			sources := sources_collect() or_return
			compiler_build(.Chibicc, false, sources) or_return
		}
	}

	if err := os.make_directory_all("build/self_tool"); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create build/self_tool: %v", err)
		return false
	}

	clang_formula := compiler_path_for("clang")
	host_bin: string
	release_bin: string

	when ODIN_OS == .Windows {
		// 1. Build native Windows PE32+ tool (debug + release) and validate PE headers.
		st, out := command_to_file({clang_formula, "--define", "TARGET_OS=Windows", "--out", "build", "build", "tools/formula_fm/build.fm"}, "build/self_tool/build-win.log") or_return
		if st.exit_code != 0 {
			fmt.eprintfln("formula: build of tools/formula_fm (Windows) failed:\n%s", string(out))
			return false
		}
		exe_bytes, exe_err := os.read_entire_file("build/formula_fm.exe", context.allocator)
		if exe_err != nil {
			fmt.eprintfln("formula: build/formula_fm.exe missing: %v", exe_err)
			return false
		}
		windows_pe_headers_check(exe_bytes, "build/formula_fm.exe") or_return

		rel_st, rel_out := command_to_file({clang_formula, "--release", "--define", "TARGET_OS=Windows", "--out", "build/self_tool/release", "build", "tools/formula_fm/build.fm"}, "build/self_tool/build-win-release.log") or_return
		if rel_st.exit_code != 0 {
			fmt.eprintfln("formula: release build of tools/formula_fm (Windows) failed:\n%s", string(rel_out))
			return false
		}
		rel_bytes, rel_err := os.read_entire_file("build/self_tool/release/formula_fm.exe", context.allocator)
		if rel_err != nil {
			fmt.eprintfln("formula: build/self_tool/release/formula_fm.exe missing: %v", rel_err)
			return false
		}
		windows_pe_headers_check(rel_bytes, "build/self_tool/release/formula_fm.exe") or_return

		// 2. Cross-compile Linux ELF64 tool and check ELF64 header.
		elf_st, elf_out := command_to_file({clang_formula, "--out", "build", "build", "tools/formula_fm/build.fm"}, "build/self_tool/build-linux.log") or_return
		if elf_st.exit_code != 0 {
			fmt.eprintfln("formula: cross-build of tools/formula_fm (Linux) failed:\n%s", string(elf_out))
			return false
		}
		elf_bytes, elf_err := os.read_entire_file("build/formula_fm", context.allocator)
		if elf_err != nil || len(elf_bytes) < 64 || elf_bytes[0] != 0x7F || elf_bytes[1] != 'E' || elf_bytes[2] != 'L' || elf_bytes[3] != 'F' {
			fmt.eprintln("formula: cross-compiled build/formula_fm has missing or invalid ELF64 header")
			return false
		}

		host_bin = "build/formula_fm.exe"
		release_bin = "build/self_tool/release/formula_fm.exe"
	} else {
		// 1. Build Linux ELF64 tool with both clang and chibicc and assert byte equality.
		st, out := command_to_file({clang_formula, "--out", "build", "build", "tools/formula_fm/build.fm"}, "build/self_tool/build-clang.log") or_return
		if st.exit_code != 0 {
			fmt.eprintfln("formula: clang build of tools/formula_fm failed:\n%s", string(out))
			return false
		}
		ch_st, ch_out := command_to_file({compiler_path_for("chibicc"), "--out", "build/self_tool/chibicc", "build", "tools/formula_fm/build.fm"}, "build/self_tool/build-chibicc.log") or_return
		if ch_st.exit_code != 0 {
			fmt.eprintfln("formula: chibicc build of tools/formula_fm failed:\n%s", string(ch_out))
			return false
		}
		clang_bytes, clang_err := os.read_entire_file("build/formula_fm", context.allocator)
		chibicc_bytes, chibicc_err := os.read_entire_file("build/self_tool/chibicc/formula_fm", context.allocator)
		if clang_err != nil || chibicc_err != nil {
			fmt.eprintln("formula: failed to read built formula_fm binaries")
			return false
		}
		if string(clang_bytes) != string(chibicc_bytes) {
			fmt.eprintln("formula: tools/formula_fm binaries built by clang and chibicc differ")
			return false
		}

		// 2. Build release Linux ELF64 tool.
		rel_st, rel_out := command_to_file({clang_formula, "--release", "--out", "build/self_tool/release", "build", "tools/formula_fm/build.fm"}, "build/self_tool/build-release.log") or_return
		if rel_st.exit_code != 0 {
			fmt.eprintfln("formula: release build of tools/formula_fm failed:\n%s", string(rel_out))
			return false
		}

		// 3. Cross-compile Windows PE32+ tool and structurally validate its headers.
		win_st, win_out := command_to_file({clang_formula, "--define", "TARGET_OS=Windows", "--out", "build", "build", "tools/formula_fm/build.fm"}, "build/self_tool/build-win.log") or_return
		if win_st.exit_code != 0 {
			fmt.eprintfln("formula: Windows cross-build of tools/formula_fm failed:\n%s", string(win_out))
			return false
		}
		win_bytes, win_err := os.read_entire_file("build/formula_fm.exe", context.allocator)
		if win_err != nil {
			fmt.eprintfln("formula: cross-compiled build/formula_fm.exe missing: %v", win_err)
			return false
		}
		windows_pe_headers_check(win_bytes, "build/formula_fm.exe") or_return

		host_bin = "build/formula_fm"
		release_bin = "build/self_tool/release/formula_fm"
	}

	// 4. Execute `check`, `modules`, and `help` on the real repository.
	check_st, check_out := command_to_file({host_bin, "check"}, "build/self_tool/check.log") or_return
	if check_st.exit_code != 0 || !strings.contains(string(check_out), "check ok") {
		fmt.eprintfln("formula: %s check failed (exit %d):\n%s", host_bin, check_st.exit_code, string(check_out))
		return false
	}
	rel_check_st, rel_check_out := command_to_file({release_bin, "check"}, "build/self_tool/check-release.log") or_return
	if rel_check_st.exit_code != 0 || string(rel_check_out) != string(check_out) {
		fmt.eprintfln("formula: %s check differed or failed (exit %d):\n%s", release_bin, rel_check_st.exit_code, string(rel_check_out))
		return false
	}

	mod_st, mod_out := command_to_file({host_bin, "modules"}, "build/self_tool/modules.log") or_return
	mod_text := string(mod_out)
	if mod_st.exit_code != 0 ||
	   !strings.contains(mod_text, "formula:os") ||
	   !strings.contains(mod_text, "formula:memory") ||
	   !strings.contains(mod_text, "formula:strings") ||
	   !strings.contains(mod_text, "formula:threads") {
		fmt.eprintfln("formula: %s modules failed (exit %d):\n%s", host_bin, mod_st.exit_code, mod_text)
		return false
	}

	help_st, help_out := command_to_file({host_bin, "help"}, "build/self_tool/help.log") or_return
	if help_st.exit_code != 0 || !strings.contains(string(help_out), "usage: formula_fm") {
		fmt.eprintfln("formula: %s help failed (exit %d):\n%s", host_bin, help_st.exit_code, string(help_out))
		return false
	}

	// 4b. Execute `docs library/utf8` (stdout + output file) and verify HTML + proc_group overloads.
	docs_st, docs_out := command_to_file({host_bin, "docs", "library/utf8"}, "build/self_tool/docs-utf8.html") or_return
	docs_text := string(docs_out)
	if docs_st.exit_code != 0 ||
	   !strings.contains(docs_text, "<!DOCTYPE html>") ||
	   !strings.contains(docs_text, "module utf8") ||
	   !strings.contains(docs_text, "is_ascii") ||
	   !strings.contains(docs_text, "proc_group") ||
	   !strings.contains(docs_text, "Overloads") ||
	   !strings.contains(docs_text, "is_ascii_bytes") ||
	   !strings.contains(docs_text, "is_ascii_string") ||
	   !strings.contains(docs_text, "</html>") {
		fmt.eprintfln("formula: %s docs library/utf8 failed or incomplete (exit %d):\n%s", host_bin, docs_st.exit_code, docs_text)
		return false
	}

	docs_file_path := "build/self_tool/utf8-written.html"
	docs_file_st, docs_file_out := command_to_file({host_bin, "docs", "library/utf8", docs_file_path}, "build/self_tool/docs-file.log") or_return
	if docs_file_st.exit_code != 0 || !strings.contains(string(docs_file_out), "docs ok:") {
		fmt.eprintfln("formula: %s docs file output failed (exit %d):\n%s", host_bin, docs_file_st.exit_code, string(docs_file_out))
		return false
	}
	docs_written, docs_written_err := os.read_entire_file(docs_file_path, context.allocator)
	if docs_written_err != nil || string(docs_written) != docs_text {
		fmt.eprintfln("formula: %s docs written file differs from stdout HTML", host_bin)
		return false
	}

	// 4c. Execute `test . tests/stdlib_utf8.fm` via formula_fm.
	test_st, test_out := command_to_file({host_bin, "test", ".", "tests/stdlib_utf8.fm"}, "build/self_tool/test-utf8.log") or_return
	if test_st.exit_code != 0 || !strings.contains(string(test_out), "1 of 1 test files pass") {
		fmt.eprintfln("formula: %s test . tests/stdlib_utf8.fm failed (exit %d):\n%s", host_bin, test_st.exit_code, string(test_out))
		return false
	}

	// 4d. Execute `build` via formula_fm and verify the produced Formula compiler runs tests.
	fm_build_st, fm_build_out := command_to_file({host_bin, "build"}, "build/self_tool/fm-build.log") or_return
	if fm_build_st.exit_code != 0 || !strings.contains(string(fm_build_out), "build ok:") {
		fmt.eprintfln("formula: %s build failed (exit %d):\n%s", host_bin, fm_build_st.exit_code, string(fm_build_out))
		return false
	}
	fm_compiler := compiler_path_for("fm-clang")
	if !os.exists(fm_compiler) {
		fmt.eprintfln("formula: %s build did not produce %s", host_bin, fm_compiler)
		return false
	}
	fm_ver_st, fm_ver_out := command_to_file({fm_compiler, "--version"}, "build/self_tool/fm-version.log") or_return
	if fm_ver_st.exit_code != 0 || !strings.contains(string(fm_ver_out), "formula ") {
		fmt.eprintfln("formula: %s --version failed (exit %d):\n%s", fm_compiler, fm_ver_st.exit_code, string(fm_ver_out))
		return false
	}

	// 4e. Execute `site . build/formula_fm_site` via formula_fm and verify generated
	// static reference site, categorized indices, stylesheet copy, inline proc_group
	// overloads with preserved member anchors, and right-hand outline badges.
	site_out_dir := "build/formula_fm_site"
	if os.exists(site_out_dir) {
		_ = os.remove_all(site_out_dir)
	}
	site_st, site_out := command_to_file({host_bin, "site", ".", site_out_dir}, "build/self_tool/site.log") or_return
	site_summary := strings.trim_space(string(site_out))
	if site_st.exit_code != 0 || !strings.contains(site_summary, "site ok:") {
		fmt.eprintfln("formula: %s site . %s failed (exit %d):\n%s", host_bin, site_out_dir, site_st.exit_code, site_summary)
		return false
	}

	if !os.exists("build/formula_fm_site/style.css") {
		fmt.eprintln("formula: build/formula_fm_site/style.css missing after formula_fm site")
		return false
	}

	root_idx_bytes, root_idx_err := os.read_entire_file("build/formula_fm_site/index.html", context.allocator)
	if root_idx_err != nil {
		fmt.eprintfln("formula: build/formula_fm_site/index.html missing: %v", root_idx_err)
		return false
	}
	root_idx_text := string(root_idx_bytes)
	if !strings.contains(root_idx_text, "Freestanding core") ||
	   !strings.contains(root_idx_text, "Executable &amp; system formats") ||
	   !strings.contains(root_idx_text, "Host OS") ||
	   !strings.contains(root_idx_text, "ref/utf8/") ||
	   !strings.contains(root_idx_text, "ref/format/") ||
	   !strings.contains(root_idx_text, "ref/modus/") {
		fmt.eprintln("formula: build/formula_fm_site/index.html missing expected sections or module links")
		return false
	}

	ref_idx_bytes, ref_idx_err := os.read_entire_file("build/formula_fm_site/ref/index.html", context.allocator)
	if ref_idx_err != nil {
		fmt.eprintfln("formula: build/formula_fm_site/ref/index.html missing: %v", ref_idx_err)
		return false
	}
	ref_idx_text := string(ref_idx_bytes)
	if !strings.contains(ref_idx_text, "utf8/") ||
	   !strings.contains(ref_idx_text, "format/") ||
	   !strings.contains(ref_idx_text, "sync/") ||
	   !strings.contains(ref_idx_text, "threads/") ||
	   !strings.contains(ref_idx_text, "modus/") ||
	   !strings.contains(ref_idx_text, "Freestanding core") ||
	   !strings.contains(ref_idx_text, "Executable &amp; system formats") ||
	   !strings.contains(ref_idx_text, "Host OS") {
		fmt.eprintln("formula: build/formula_fm_site/ref/index.html missing expected module links or categories")
		return false
	}

	utf8_site_bytes, utf8_site_err := os.read_entire_file("build/formula_fm_site/ref/utf8/index.html", context.allocator)
	if utf8_site_err != nil {
		fmt.eprintfln("formula: build/formula_fm_site/ref/utf8/index.html missing: %v", utf8_site_err)
		return false
	}
	utf8_site_text := string(utf8_site_bytes)
	if !strings.contains(utf8_site_text, `id="is_ascii"`) ||
	   !strings.contains(utf8_site_text, `id="is_ascii_bytes"`) ||
	   !strings.contains(utf8_site_text, `id="is_ascii_string"`) ||
	   !strings.contains(utf8_site_text, "overload-list") ||
	   !strings.contains(utf8_site_text, "On this page") ||
	   !strings.contains(utf8_site_text, "outline-count") ||
	   strings.contains(utf8_site_text, `<section class="decl" id="is_ascii_bytes">`) ||
	   strings.contains(utf8_site_text, `<section class="decl" id="is_ascii_string">`) {
		fmt.eprintln("formula: build/formula_fm_site/ref/utf8.html missing inline proc_group overloads, anchors, or outline")
		return false
	}

	// 5. Negative check: verify malformed repository triggers exit 1 and clear diagnostics.
	bad_root := "build/self_tool/bad_repo"
	bad_fragments := fmt.tprintf("%s/changelog.d", bad_root)
	if os.exists(bad_root) {
		_ = os.remove_all(bad_root)
	}
	if err := os.make_directory_all(bad_fragments); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create %s: %v", bad_fragments, err)
		return false
	}
	defer _ = os.remove_all(bad_root)

	if err := os.write_entire_file(fmt.tprintf("%s/CHANGELOG.md", bad_root), transmute([]byte)string("# Wrong\n")); err != nil {
		fmt.eprintfln("formula: cannot write bad CHANGELOG.md: %v", err)
		return false
	}
	if err := os.write_entire_file(fmt.tprintf("%s/bad-fragment.md", bad_fragments), transmute([]byte)string("type: Unknown\n\nno bold\n")); err != nil {
		fmt.eprintfln("formula: cannot write bad fragment: %v", err)
		return false
	}
	if err := os.write_entire_file(fmt.tprintf("%s/ROADMAP.md", bad_root), transmute([]byte)string("# Roadmap\n\n## Now\n\nnot a bullet\n")); err != nil {
		fmt.eprintfln("formula: cannot write bad ROADMAP.md: %v", err)
		return false
	}

	bad_st, bad_out := command_to_file({host_bin, "check", bad_root}, "build/self_tool/bad-check.log") or_return
	bad_text := string(bad_out)
	if bad_st.exit_code != 1 ||
	   !strings.contains(bad_text, "the title is not # Changelog") ||
	   !strings.contains(bad_text, "the name is not <yyyymmdd-hhmmss>-<subject>.md") ||
	   !strings.contains(bad_text, "line 1 is not type:") ||
	   !strings.contains(bad_text, "the line is not an entry of the form - **summary**: text") {
		fmt.eprintfln("formula: %s check on malformed repo must fail with diagnostics (exit %d):\n%s", host_bin, bad_st.exit_code, bad_text)
		return false
	}

	fmt.printfln("self_tool: %s verified (%s; %s)", host_bin, strings.trim_space(string(check_out)), site_summary)
	return true
}
