## Fix File.position and File.size returning USize.max_value() on seek error

When seeking failed on an open `File` (such as a non-seekable descriptor), `File.position()` and `File.size()` returned `USize.max_value()` instead of `0`.

`File.position()` and `File.size()` now return `0` and set `errno()` when seeking fails.
