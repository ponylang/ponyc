## Fix `\noalloc, inline\` methods that allocate

A method with both the `\noalloc\` and the `\inline\` annotation could allocate on the heap, although `ponyc` had checked it and reported no error.

```pony
primitive Lookup
  fun \noalloc, inline\ apply(table: Table, n: U64): U64 =>
    table.find(Key(n))
```

`ponyc` can put the `Key` on the stack if it inlines `find`. When code without `\noalloc\` called `Lookup`, `ponyc` could copy `Lookup` into that code first and then decide not to inline `find` there. That copy allocated the `Key` on the heap. The copy that `ponyc` checked didn't. This happened in release builds, with and without `--thin-lto`.

A `\noalloc, inline\` method no longer allocates in the code that it's inlined into.
