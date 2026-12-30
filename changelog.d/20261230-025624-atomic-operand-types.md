type: Fixed

**Atomic operands and fence arguments**: Atomic intrinsics and methods now report incompatible operands with `E8001` and show the expected type. This retires `E4168`. Atomic initialization, assignment and calls apply implicit `#as` projection. Atomic methods reject missing values and extra arguments. Each fence takes at most one order.
