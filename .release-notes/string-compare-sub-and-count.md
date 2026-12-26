## Fix wrong results of `String.compare_sub` and `String.count`

- `compare_sub` with `ignore_case = true` ignored the case only to find out whether two letters are the same. If they weren't, it compared them with their case. So `"B"` came before `"a"`. Now it comes after it. For the same reason, upper case letters now come after the characters between `Z` and `a`, such as `_`, as lower case letters do.
- `compare_sub` returned `Less` if both offsets are outside their strings. Nothing is left to compare then, so it now returns `Equal`.
- `count` ignored `offset` if the two strings are equal. `"abc".count("abc", 1)` returned 1. It now returns 0.
- `"".count("")` returned 1. It now returns 0, as `count` does for an empty string in any other string.
