## `File` no longer writes queued data or syncs when it is garbage collected

When a `File` was garbage collected without a call to `dispose`, its `_final` wrote any data queued with `queue` or `queuev` and synced the file if it had been written. Its `_final` now only closes the file, so queued data that was never written is lost and nothing is synced. Call `dispose` when you are done with a `File`. It writes queued data, syncs the file if its path has the `FileSync` capability, and closes it.

Before:

```pony
use "files"

actor Main
  new create(env: Env) =>
    let path = FilePath(FileAuth(env.root), "log.txt")
    let file = File(path)
    file.queue("queued line\n")
```

0.78.2 wrote the queued line when the `File` was garbage collected. Now the line is lost unless the program calls `dispose`, directly or through a `with` block:

```pony
use "files"

actor Main
  new create(env: Env) =>
    let path = FilePath(FileAuth(env.root), "log.txt")
    let file = File(path)
    file.queue("queued line\n")
    file.dispose()
```

A `FileStream` is unchanged: it writes the data from each `print`, `write`, `printv` and `writev` as the behaviour runs, and when it is garbage collected it still syncs its file before the file is closed.
