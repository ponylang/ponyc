## Fix CompileSession leaking its compilation state when it is never disposed

A `CompileSession` in the `pony_compiler` library freed its compilation state only in `dispose()`. A session that was garbage collected without a call to `dispose()` leaked that state. In a test that made 2000 sessions whose compiles failed before they loaded any source, and disposed none of them, the process used about 22 MB more memory than the same test with `dispose()`.

A session now frees its compilation state when it is garbage collected. `dispose()` still frees the state at once, and it is still the way to free it at a known time. The compilation state is memory the garbage collector doesn't track. Its size doesn't make a collection run sooner, so a session can be collected long after its last use.
