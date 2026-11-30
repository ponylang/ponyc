## Move a boxed number to the stack when a match tests it

On 64-bit targets, ponyc puts a number wider than 32 bits, such as a `U64`, in a heap-allocated box when it stores the number in a union-typed value. In optimized builds, ponyc moves a box to the stack when no other code keeps a reference to the box. A `match` on the union stopped that move, so the box stayed on the heap. In a tight loop, the allocations took most of the run time. ponyc now moves these boxes to the stack. A loop that matches a `(U64 | None)` no longer allocates on each pass.
