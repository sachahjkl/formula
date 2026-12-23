type: Fixed

**Text addresses in `#run`**: Text literals and constant `cstring` arguments with the same bytes share one address per run. Views into loaded files keep their file identity and byte offset.
