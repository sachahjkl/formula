type: Changed

**Linux library names in `#foreign`.** Use the shared object's SONAME, such as `libc.so.6` or `libm.so.6`, in place of `system:c` or `system:m`. Native Linux executable builds now reject a required symbol that only another library exports.
