type: Fixed

**`os.make_directory_all` succeeds when another process creates the same folder at the same time**: it looked whether each folder existed before it created it, so a folder that appeared between the look and the creation gave `.Invalid_Dir`. On Linux, about 8 of 2,400 calls failed with 8 threads creating one path.
