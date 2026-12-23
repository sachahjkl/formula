type: Fixed

**Array keys and computed elements.** If `#run` changes a view, earlier array keys and element values keep the bytes they read.
Each computed element reads the current bytes when it starts.
Range keys can cross a machine word boundary. If several initializers write the same index, constant reads use the last value.
