type: Changed

**Prepare generic loop bodies in parallel in Perf.** When a generic procedure starts with `#for`, workers can prepare its iterations from current source. The checker still evaluates each field and condition.
