type: Fixed

**Smaller code for `or_return`**: failure paths reuse the zeroed return buffer for named results that stay at their initial value.
