## Fix `Directory.open_file` and `Directory.create_file` error and directory handling across platforms

On macOS and Windows, `Directory.open_file` and `Directory.create_file` returned an invalid `File` without raising an error when opening or creating failed, diverging from Linux and the BSDs. Both methods now raise an error on failure on every platform.

On Linux and the BSDs, `Directory.open_file` returned a `File` for subdirectories and for symlinks to directories, and opened named pipes, blocking indefinitely when the pipe had no writer. `Directory.open_file` now raises an error on every platform when the target is a directory or a named pipe, including a named pipe that has a writer.
