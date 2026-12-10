type: Fixed

**A program reads its environment once**: on Linux each `os.lookup_env` read `/proc/self/environ` again and tested each byte, so the start of `formula` grew with the size of the environment: 15.8 million instructions for `formula --version` in a shell of 18 KiB of variables, 0.4 million now, and a build no longer depends on the environment. `std:collections` copies the elements of an array in one move of memory when it grows, appends a slice or inserts.
