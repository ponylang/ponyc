## Fix `FilePath.mkdtemp` hanging when it can't create the directory

`FilePath.mkdtemp` never returned when it couldn't create the temporary directory for a reason other than a name collision. For example, when the parent directory wasn't writable or the prefix was too long, `mkdtemp` retried with new names forever and kept one CPU core busy.

`mkdtemp` now retries with a new name only when the name already exists. For any other failure, it raises an error.
