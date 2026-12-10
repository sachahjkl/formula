type: Changed

**`windows.dll_exports` gives the first Windows that exports a name**: a third result, the version as major << 48 | minor << 32 | build, or 0 when Windows 10 1809 (10.0.17763), the oldest Windows that formula supports, exports the name. The export lists of `std:sys/windows` hold that version after each such name (`SetProcessDefaultCpuSetMasks 10.0.20348`): of their 8,845 names, 130 come with 10.0.20348 and 44 with 10.0.26100. `formulatool windows_exports` reads the versions from the DLLs of reference releases of Windows with `--references`, which replaces `--present`.
