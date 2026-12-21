## Fix `Directory.rename` failing on FreeBSD

On FreeBSD, `Directory.rename` failed when the target path resolved through the target directory, which is the normal case. Capsicum limits each directory's descriptor to the rights its capabilities grant, and Pony never granted the right to rename into a directory. A `Directory` with `FileCreate` now grants it, matching what `Directory.rename` already requires of the target directory.
