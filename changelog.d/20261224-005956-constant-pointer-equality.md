type: Fixed

**Constant pointer comparisons.** Module and local constants now compare addresses directly or through names. Equality uses the storage target and byte offset. A comparison that needs a runtime address reports an error at the initializer.
