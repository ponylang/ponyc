## Fix `pony_bench` printing `nan` for the standard deviation and warming up for too long

`pony_bench` could print `nan` as the relative standard deviation of a benchmark. That happened with long samples that were close together, because of rounding errors.

The warmup could also run more iterations than `max_iterations` in the `BenchConfig`. With a limit of 5, it could run 100. Only the samples after the warmup kept to the limit.
