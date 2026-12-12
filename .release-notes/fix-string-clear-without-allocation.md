## Fix a crash when clearing a String that has no allocated memory

`String.clear()` and `String.unshift(0)` crashed with a segfault on a string that has no allocated memory. Some empty strings have no allocated memory, for example one left by `trim_in_place(0, 0)` or `chop(0)`, or one built with `String.from_iso_array` from an empty array:

```pony
let s = String .> append("hello")
s.trim_in_place(0, 0)
s.clear()   // used to segfault
```

Both now empty the string without crashing.
