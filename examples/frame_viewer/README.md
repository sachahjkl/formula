# Frame viewer

Inspect a moving test pattern from a second process. The color bars show channel order.
The moving line shows a torn frame if its top and bottom no longer align.
Compare the number in the image with the frame counter in the side panel.

## Run on Linux

Build both programs from the repository root. They use only Formula and its standard library.

```sh
./build/formula build examples/frame_viewer/producer -o build/frame-producer
./build/formula build examples/frame_viewer/viewer -o build/frame-viewer
```

Run `./build/frame-viewer` in one terminal. Run `./build/frame-producer` in another.
Either program can start first. Use the same Linux account for both.
The viewer reads only the producer's synthetic images.

- **Ctrl+P** pauses or resumes the preview. The producer keeps running.
- **Ctrl+F** switches between native size and a 2× preview.
- **Ctrl+S** stops the producer. Start it again to reconnect.
- **Ctrl+Q** or **Escape** closes the viewer. To stop both, press **Ctrl+S** first.

The viewer waits for a new publication before it displays an image.
If the producer exits, the viewer keeps the last image.
If the producer crashes, 30 ticks without a new publication mark the feed as disconnected.
The viewer requests one tick every 33 ms. The producer stops after at most 1,000,000 iterations.

## Frame ownership

Both programs map the same fixed-size file before the event loop starts.
The file holds three 320 × 180 BGRA8 frames. Each row has 1,280 bytes.
The viewer ignores the alpha byte. No pointer crosses the process boundary.

The producer claims a free slot other than the latest publication.
It finishes the image, releases the slot, then publishes its index and generation in one atomic word.
The viewer claims the published slot and checks the word again.
If the word changed, the viewer releases the slot and tries again on the next tick.
Otherwise it retains the slot until it acquires a replacement or exits.
A paused viewer holds one slot. The producer can alternate between the other two.

Each role holds a separate nonblocking file lock.
After a crash, the next instance of that role can reclaim its abandoned slots.
The files persist so that a restart uses the same mapping as the surviving process.
After both programs exit, you can remove them:

```sh
rm -f "/dev/shm/formula-frames-v1-$(id -u)."{pixels,producer,viewer}
```
