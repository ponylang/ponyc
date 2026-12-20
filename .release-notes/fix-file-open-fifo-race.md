## Fix `File.open` blocking forever when a named pipe replaces the file

`File.open` checks that its path is not a directory or a named pipe before it opens it. If another process replaced the file with a named pipe between that check and the open, the open blocked until a writer appeared, which could be forever. On Linux, macOS and the BSDs, `File.open` now rejects the named pipe with `FileError` instead of blocking. `OpenFile` also returns `FileError` in this case, and `Directory.open_file` on macOS raises an error.

On these platforms `File.open` no longer waits inside the open. On Linux, opening a file that another process holds a lease on now returns `FileError` instead of waiting for the lease to break. Opening a device that waits until it is ready now returns at once. Reads from the opened file still block as before.
