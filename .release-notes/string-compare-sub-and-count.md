## Fix wrong results of `String.compare_sub` and `String.count`

- `compare_sub` with `ignore_case = true` ignored the case only to find out whether two letters are the same. If they weren't, it compared them with their case. So `"B"` came before `"a"`. Now it comes after it.
- `compare_sub` returned `Less` if both offsets are past the end of their strings. Nothing is left to compare then, so it now returns `Equal`.
- `count` ignored `offset` if the two strings are equal. `"abc".count("abc", 1)` returned 1. It now returns 0.
