type: Changed

**Shorter bit extraction and loop dependencies.** Release builds can reuse inserted fields and combine repeated affine loop updates. Baseline amd64 counts leading and trailing zeros without branches.
