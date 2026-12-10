type: Changed

**Anonymous procedures are named by their place**: a procedure literal is `<owner>$literal<offset>` in symbol tables, debug information, backtraces and `#procedure` (`main$literal1201` for the literal at byte 1201 of the file of `main`), where it was `__anon_proc_<number>`, and a closure is named the same way instead of `__closure_proc_<number>`. A declaration added in another module no longer renames them, so a program whose sources did not change keeps its bytes.
