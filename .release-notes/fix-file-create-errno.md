## Fix `File.create` reporting an error for a file it opened

When the `FilePath` lacked both the `FileCreate` and `FileStat` capabilities, `File.create` opened an existing file but still reported `FileError`. `CreateFile` then returned the error and dropped the open file. `File.create` now opens an existing file without error when the `FilePath` lacks `FileCreate` and `FileStat`. Without `FileCreate`, it still reports `FileError` for a file that doesn't exist and doesn't create it.
