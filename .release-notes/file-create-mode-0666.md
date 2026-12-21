## Create new files with mode 0666 before the umask on every platform

`File.create` and `CreateFile` created new files with mode `0644` before the umask, while `Directory.create_file` on Linux and the BSDs used `0666`. With a umask of `002`, the same program made group-writable files through one call and not the other. Both now use `0666`, less the umask, on every POSIX platform. With the common umask of `022`, new files are still `0644`. Windows is unchanged.

If your program runs with a umask of `002` or `000`, files it creates with `File.create` or `CreateFile` are now writable by the group or by everyone. To restrict a file, call `chmod` with a `FileMode` such as `FileMode .> private()`.
