## Fix `pony_bench` reporting processor cycles as nanoseconds

On x86, `pony_bench` measured synchronous benchmarks in processor cycles, but reported the results as nanoseconds. On a processor whose cycle counter runs at 3.8 GHz, a benchmark that takes 10,000 nanoseconds was reported with 38,000. You couldn't compare the results with those of an asynchronous benchmark, or with those from another computer. `max_sample_time` in `BenchConfig` was also in cycles, so samples ended too early.

Both are now in nanoseconds. On x86, results of synchronous benchmarks from earlier versions aren't comparable with the new ones, and running a benchmark takes longer, because the samples are as long as they should be.
