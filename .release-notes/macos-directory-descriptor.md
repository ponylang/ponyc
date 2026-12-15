## Fix `Directory` on macOS resolving names by path instead of through its descriptor

A `Directory` holds an open descriptor for its directory. On Linux and the BSDs, its methods resolve a name through that descriptor. On macOS, every method that takes a name, except `remove`, built a path from the `Directory`'s path and the name, and `entries` opened the directory by its path. If the directory was moved, or a part of its path was replaced with a symlink, after the `Directory` was created, those methods acted on whatever was at the path, not on the directory the `Directory` held.

`entries`, `open`, `mkdir`, `create_file`, `open_file`, `infoat`, `chmodat`, `chownat`, `touchat`, `set_time_at`, `symlink` and `rename` now go through the descriptor on macOS too.

Four behaviours on macOS now match Linux and the BSDs:

- `create_file` and `open_file` raise an error when the file can't be opened. Before, they returned a `File` that wasn't valid.
- `create_file` asks for mode 0666, and the umask then applies. The old mode was 0644.
- An empty name no longer means the directory itself. `infoat("")` raises an error, and `chmodat("")`, `chownat("")`, `set_time_at("")` and `touchat("")` return false.
- A name such as `link/../file`, where `link` is a symlink, is resolved by the operating system from the directory that `link` points to. Before, the `..` was removed from the path text first.

Two fixes also change Linux and the BSDs:

- `Directory.open` raises an error when the name can't be opened as a directory. Before, it returned a `Directory` that every method treated as disposed.
- `Directory.mkdir` no longer returns false for a directory that it created after the `Directory`'s own directory was moved.
