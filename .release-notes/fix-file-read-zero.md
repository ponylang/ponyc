## Fix File.read(0) and File.read_string(0) setting FileEOF

Calling `File.read(0)` or `File.read_string(0)` on an open file set `errno()` to `FileEOF` even when unread data remained, and on Windows `File.read(0)` could trigger the C runtime invalid-parameter handler. Iterating over `FileLines(file, 0)` also yielded 0 lines from non-empty files.

`File.read(0)` and `File.read_string(0)` now return an empty `Array[U8]` or `String` without changing `errno()`. `FileLines` now clamps `min_read_size` to at least `1`, so iterating over `FileLines(file, 0)` yields all lines in the file.
