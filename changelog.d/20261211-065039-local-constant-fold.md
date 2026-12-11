type: Changed

**A local constant has the type of the same constant in a module**: `LENGTH :: len("abc")` in a body is an untyped integer, so `small: u8 = LENGTH` builds, as it does at the level of the module.
