type: Fixed

**Keep the values computed in a constant aggregate.** A later `#run` can change the bytes behind a view.
Earlier byte reads, `cstring` lengths and comparisons keep their results.
This also applies to bit field initializers and bit set members and range bounds.
