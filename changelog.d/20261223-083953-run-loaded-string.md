type: Fixed

**String views returned by `#run`**: after a change to `#load` bytes, a returned string keeps its offset and the bytes after the first NUL. An empty view keeps its non-null address.
