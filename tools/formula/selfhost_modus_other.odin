#+build !linux
package formula_tool

selfhost_modus_module_check :: proc(bytes: []byte) -> (export_count: int, rebase_count: int, ok: bool) {
	_ = bytes
	return 0, 0, true
}
