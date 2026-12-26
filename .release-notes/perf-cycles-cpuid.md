## Fix `Time.perf_begin` and `Time.perf_end` letting other code into the measured block in release builds

`Time.perf_begin` and `Time.perf_end` stop the processor from moving instructions into or out of the code that you measure. In a release build, the compiler removed the instruction that does that. So the processor could run code from before `perf_begin` or after `perf_end` during the measurement. A build with `--debug` was correct.
