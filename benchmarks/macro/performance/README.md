# Performance Benchmarks

Programs for measuring Pony runtime performance. Each subdirectory is a standalone Pony program that measures one runtime behavior and prints its results as CSV.

| Benchmark | What it measures |
|-----------|-----------------|
| [message-ubench](message-ubench/) | Actor message-passing throughput |
| [pinned-pingpong](pinned-pingpong/) | Round trips between a pinned actor and an unpinned one |
