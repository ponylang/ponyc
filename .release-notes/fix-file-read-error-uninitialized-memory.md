## Fix File.read and File.read_string returning uninitialized memory on read error

When a read failed, `File.read` returned an `Array[U8]` containing the requested number of uninitialized bytes instead of an empty array, and `File.read_string` returned a `String` containing uninitialized bytes covering its entire allocated buffer. On a failing `File`, `FileLines` returned lines of uninitialized memory or looped indefinitely instead of stopping on the error.

`File.read` and `File.read_string` now return an empty `Array[U8]` or `String` when a read fails, with `errno()` set to the error, and `FileLines` stops on read errors.
