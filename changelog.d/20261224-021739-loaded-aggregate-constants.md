type: Fixed

**Byte views in native constants**: Named untyped strings now work as byte slices in aggregate constants and static initializers. Views of a loaded file keep its shared storage, including in images without a startup procedure.
