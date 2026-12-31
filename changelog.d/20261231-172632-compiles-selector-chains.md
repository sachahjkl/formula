type: Fixed

**Long field chains in `compiles`.** The checker avoids repeating type inquiries when a field shares its name with an unrelated static member. A chain of 144 links used 83% fewer build instructions in the single-thread regression case.
