type: Changed

**`formula test` runs the files of a folder as parallel jobs**: each file in each mode is a job on a pool of `--threads` workers, so `tests/` takes 28 s instead of 3 min 45 s. The terminal shows each file as it ends and names the oldest file that runs; the plain and JSON forms and the summary list the files in the order of the folder.
