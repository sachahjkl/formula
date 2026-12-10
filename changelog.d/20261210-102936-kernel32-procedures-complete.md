type: Fixed

**`windows.KERNEL32_PROCEDURES` names each procedure of kernel32 that std:sys/windows declares**: it missed 51 of the 126, so a Windows program built with that list trapped at its first call of one of them, as `examples/http_server` did in `AddVectoredExceptionHandler` of std:threads/fiber.
