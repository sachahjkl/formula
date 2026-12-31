# Check two PNG headers

Run these commands from the repository root:

```sh
./build/formula build examples/service_task_transfer -o build/check-headers
./build/check-headers site/build-view-code.png site/build-view-flame.png
```

The caller reads the first 33 bytes of each input. Each worker receives one header through an `Input` service.
The PNG decoder checks the signature, IHDR fields and checksum. It does not read the image pixels.

The caller transfers a separate local value to each task. The group waits for every started worker.
After submission, the caller can inspect each slot's status and error code. It cannot read the transferred headers.
If a worker reports an error, the group can skip the other worker.

Exit codes:

- `0`: Both headers passed.
- `1` through `9`: A worker returned a `std:media/image.Image_Error` code. A checksum mismatch returns `6`.
- `10`: Supply two readable files with at least 33 bytes each.
- `11`: The task group failed without a worker error code.
