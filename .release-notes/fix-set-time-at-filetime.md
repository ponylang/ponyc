## Fix `Directory.set_time_at` and `Directory.touchat` checking the wrong capability

`Directory.set_time_at` and `Directory.touchat` required the `FileChown` capability instead of `FileTime`. On every platform, a `Directory` with `FileTime` but without `FileChown` could not change timestamps. On Linux, OpenBSD, and DragonFly BSD, a `Directory` with `FileChown` but without `FileTime` could change them.

Both methods now require `FileTime`, like `FilePath.set_time`. They still require `FileLookup`. If you restrict a `Directory`'s capabilities and call `set_time_at` or `touchat`, include `FileTime`.
