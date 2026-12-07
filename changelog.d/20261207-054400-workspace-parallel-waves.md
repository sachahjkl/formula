type: Changed

**Parallel body checking on build-program workspace waves.** Workspace sub-compilations now inherit the host thread count and check procedure bodies across parallel speculative waves while deferring waiting names and delivering `Typechecked` messages in canonical source order, plus checking synthetic procedures lifted during each wave.
