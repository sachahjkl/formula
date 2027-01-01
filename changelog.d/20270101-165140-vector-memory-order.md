type: Fixed

**Reads after vector stores and volatile accesses**: Optimized programs now read the updated bytes after a conditional vector store. They also observe writes made by a fault handler during a volatile access.
