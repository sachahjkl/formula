type: Changed

**Declare a foreign library and its calling convention once.** Write `#foreign "libc.so.6" "c" { puts :: proc(text: cstring) -> i32 }`. Each procedure inherits the block convention unless it specifies its own.
