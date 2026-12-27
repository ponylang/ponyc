## Fix `Directory.entries` leaving out entries if the directory can't be read

If reading a directory failed, for example because of an I/O error, `Directory.entries` returned only the entries that it had read so far. That could be an empty array, as for an empty directory. It now raises an error.

`FilePath.walk` skips a directory that it can't list. It now also does that if only a part of the listing fails, and no longer calls the handler with that part. `FilePath.remove` returns `false` and leaves the entries of such a directory alone.
