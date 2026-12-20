## Fix File.dispose dropping queued writes and misreporting write errors

`File.dispose` previously skipped flushing queued writes whenever `errno()` was not `FileOK`, such as after reading to the end of a file (`FileEOF`) or after an earlier error on a still-open file. Those queued writes were discarded when the file closed.

In addition, when flushing queued writes inside `File.dispose` failed with a write error, `File.dispose` overwrote `errno()` with `FileBadFileNumber` instead of reporting the write error.

`File.dispose` now flushes queued writes regardless of prior `errno()` state and preserves the write error in `errno()` when flushing fails.
