type: Fixed

**Polymorphic instantiation depth guard**: recursive polymorphic records and procedures such as `Box($T)` containing `Box(^T)` now report a clean compile error instead of overflowing the compiler stack.
