## Fix the pool_memalign allocator continuing after an allocation fails

In a ponyc built with `PONY_USES=pool_memalign`, a release build kept running after the system refused an allocation, and then used an invalid pointer. A debug build stopped with an assertion failure. Now both print "out of memory" and stop, as the default allocator does.
