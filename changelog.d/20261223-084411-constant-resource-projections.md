type: Fixed

**Projections keep shared resource addresses.** When `#run` changes a loaded file, a projected `string`, `cstring` or `[]u8` keeps its offset into the same private copy.
