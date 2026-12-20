type: Fixed

**GPT partition layouts**: A flexible partition now takes the largest contiguous range that leaves room for later partitions. The planner rejects sector counts that do not fit without overflowing.
