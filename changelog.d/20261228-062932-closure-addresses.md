type: Fixed

**Callback addresses in records and arrays.** The checker now tracks reads and writes through callback pointers in arguments passed by value.
It rejects a returned callback that still captures a local variable after such a write.
