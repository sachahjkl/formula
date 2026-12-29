type: Fixed

**Column assignments and slices.** Single row assignments resolve their target before evaluating the source. Indexing and reslicing keep the original column pointers when a bound changes them. The compiler tracks callbacks through `#soa[]` columns, copied descriptors and calls.
