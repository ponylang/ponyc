## Fix pony-lsp ranges that end before the last of several joined strings

If a method ended with strings that are joined by a `+`, `pony-lsp` could end its range before the last one:

```pony
fun two(): String =>
  "a" +
    "b"
```

The outline ended `two` one line too early, and so did its fold and the steps of expand selection. They now end after `"b"`.

`pony-mutate` reported a mutation of such a string at the `+` only. It now includes the string after it, if that's on the same line. The end column of a string on several lines isn't past the end of its first line anymore.

If you use the `pony_compiler` library, `AST.end_pos` and `AST.span` now return the end of the last string for strings that the compiler joined. `AST.token_len` returns the number of bytes from the position of the joined string to that end.
