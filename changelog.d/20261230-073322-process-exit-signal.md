type: Added

**Process exit signals.** `std:os.process_wait` and `std:os.process_run` now report the terminating POSIX signal in `signal`. A child killed by SIGKILL and a child that exits with code 137 both report 137. Only the first reports signal 9.
