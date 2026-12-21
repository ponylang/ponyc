## Fix `File.create` emptying an existing file

`File.create` and `CreateFile` are documented to keep the contents of a file that already exists. They emptied the file instead if the `FilePath` lacked the `FileStat` capability, or if another process created the file after `File.create` checked whether it existed. `Directory.create_file` on macOS and Windows could also empty a file that another process created in that window. These calls now always keep existing contents.

To replace an existing file's contents, call `set_length(0)` on the `File` after opening it. This requires the `FileTruncate` capability.
