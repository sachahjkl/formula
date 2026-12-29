type: Fixed

**Native image limits.** The compiler rejects code, data and jump tables that exceed the image layout (E7094). It reports an out-of-range branch or reference with E7095 before writing the image.
