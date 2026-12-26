## Fix `String` methods that read or write memory outside of the string

Some methods of `String` used memory next to the string, in programs that don't use FFI:

- `delete` with a length of 0 could write a zero behind the string. After `chop`, that's the first byte of the other half, which can be a `val` that another actor reads.
- `at` could compare bytes in front of the string if the offset was before its start, and return `true` for text that isn't in the string.
- `read_int` could read a `0x` or `0b` prefix in front of the string if the offset was before its start, and return a number.
- `shift` and `push_utf32` could read a few bytes behind the string. That didn't change their results, but another actor could be writing there.

This printed `true`, because the byte in front of `part` is a "b":

```pony
actor Main
  new create(env: Env) =>
    let part: String val = "abcdef".trim(2, 5) // "cde"
    env.out.print(part.at("bcde", -4).string())
```

`delete` changes nothing now if the length is 0. For an offset before the start, `at` returns `false` and `read_int` returns `(0, 0)`.

`rfind` had a related bug. It searched the whole string if the offset was before the start, or too close to it for the text to fit. `"abcabc".rfind("abc", 0)?` returned 3. It raises an error now.
