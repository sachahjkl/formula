type: Fixed

**Use variables exported by native libraries.** Reads, writes and addresses now refer to the library's storage on Apple Silicon, Linux amd64 and Windows amd64. This includes constants such as CoreText's `kCTFontURLAttribute`.
