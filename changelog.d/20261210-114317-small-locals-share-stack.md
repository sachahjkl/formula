type: Changed

**Smaller stack frames for each program**: locals and temporaries of any size that are never live together now share one place in the frame, not only those of 64 bytes or more, in debug and release builds. A procedure with a `switch` of many arms needs the frame of its largest arm: in the compiler, `ct_eval_intrinsic` went from 7,152 to 928 bytes and the sum of all frames fell by 3.3%, at no cost in compile time.
