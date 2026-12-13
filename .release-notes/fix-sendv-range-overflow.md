## Fix `RuntimeBackend.sendv` sending uninitialized memory for an out-of-range `from` and `count`

`RuntimeBackend.sendv` is supposed to raise an error when `data` has fewer than `from + count` entries. When `from + count` was larger than `USize.max_value()`, `sendv` didn't raise. Instead it crashed or sent bytes from arbitrary memory to the peer. It also returned a result instead of raising when `from` was past the end of `data` and `count` was 0. Now `sendv` raises an error for any `from` and `count` that reach past the end of `data`.
