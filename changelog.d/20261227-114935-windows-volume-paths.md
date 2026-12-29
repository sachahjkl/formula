type: Fixed

**Windows volume paths.** `path.parent` and `path.normalize` stop at a drive, device volume or UNC share root by default. `os.absolute_path` resolves a drive-relative name such as `D:file.fm` from that drive's working directory.
