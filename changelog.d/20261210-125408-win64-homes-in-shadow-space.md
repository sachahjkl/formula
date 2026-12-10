type: Changed

**Smaller frames on Windows**: a procedure of the Win64 convention keeps its parameter registers in the 32 bytes that its caller reserves for them above the return address, as the Microsoft x64 ABI intends, instead of 64 bytes of its own frame, and stores only the registers that hold parameters. Each frame of `formula.exe` loses 64 bytes, its code 0.7%, and `formula.exe` 48 KiB.
