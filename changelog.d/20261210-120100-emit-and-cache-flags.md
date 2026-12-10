type: Changed

**`--emit`, `--cache` and `-O`**: `--emit exe|obj|module|ir` replaces `--emit-obj` (`--emit obj`) and also writes a Modus module or the IR of each procedure; `--cache auto|always|never|verify` replaces `--cache`, `--no-cache` and `--cache-verify`; `-O` replaces `-O2`. With no `-o`, `formula build` writes its output under the name of the root (`hello.fm` gives `hello`), not `a.out`.
