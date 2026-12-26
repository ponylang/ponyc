## Fix `pony_bench` reporting a wrong median

If a benchmark had an even number of samples, and 20 is the default, `pony_bench` took the median from the wrong two samples. The reported median could be wrong. With two samples, `pony_bench` used 0 as the median.
