type: Changed

**Arena lifetime warnings follow helper returns.** A2012 traces views returned by direct calls, including whole-file reads, back to their arena. It also follows allocator and view copies stored in local record fields.
