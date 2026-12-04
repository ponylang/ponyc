## Fix `DoNotOptimise.observe` not keeping writes

`DoNotOptimise.observe()` is meant to stop the compiler from removing writes to an object that you passed to `DoNotOptimise.apply`. With full LTO, the compiler could still remove such a write when a later write to the same field followed the `observe()` call, so a benchmark could measure less work than its code does. For example, the first assignment below could be removed:

```pony
DoNotOptimise[Cell](cell)
cell.x = n + 7
DoNotOptimise.observe()
cell.x = n + 9
DoNotOptimise.observe()
```

Both writes now stay. Reads of an object after you pass it to `DoNotOptimise.apply` also stay: the compiler no longer reuses a value that it read before the call.
