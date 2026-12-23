## Fix `File.sync` and `File.datasync` reporting an error on success on Windows

On Windows, `File.sync` and `File.datasync` set `errno()` to `FileError` when your data was written to the disk, and left it unchanged when the sync failed. `File.dispose` syncs a file that you wrote to, so it did the same. Now `errno()` is only set if the sync fails, like on the other platforms.

Windows can't sync a file that's open only for reading, such as one from `OpenFile`. A sync of a file like that never worked, and now it sets `errno()` to `FileError`. The same goes for devices such as `NUL`, which you can write to but not sync.
