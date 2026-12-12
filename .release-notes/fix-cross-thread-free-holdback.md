## Fix large allocations freed on another thread staying unusable

When a scheduler thread freed a large allocation (more than 32 KiB) that a different scheduler thread had made, the memory could wait on the freeing thread until 32 frees of that thread's memory had piled up, or until the freeing thread went idle. The thread that made the allocation couldn't reuse that memory while it waited, so it reserved more. On 32-bit platforms, this could use up the address space and abort the program with "out of memory".

Now a freed allocation larger than 32 KiB goes back to the thread that made it no later than when the freed memory waiting for that thread adds up to 1 MiB, and an allocation larger than 1 MiB goes back at once. As before, the freeing thread first keeps a few freed allocations of each size up to 1 MiB for its own reuse.
