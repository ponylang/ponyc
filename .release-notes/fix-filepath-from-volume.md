## Fix `FilePath.from` accepting a path on another volume

`FilePath.from` accepted a result on a different volume when its text started with the base path. On Windows, from a base of `/`, a `path'` such as `//host/share/file` or `\\?\C:\file` produced a `FilePath` on another volume, outside the base. `FilePath.from` now rejects a result on a different volume from its base.

On Linux, macOS and the BSDs, a `path'` that starts with exactly two slashes, such as `//foo/bar` from a base of `/`, is now also an error. It used to produce a `FilePath` for `/foo/bar`. Use a single leading slash instead.
