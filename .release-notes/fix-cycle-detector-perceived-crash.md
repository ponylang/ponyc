## Fix cycle detector crash when actors form overlapping reference cycles

A Pony program could crash with an assertion failure in the garbage collector's cycle detector when several actors that referenced each other became unreachable at the same time. The crash depended on the allocator's memory layout, so it appeared on some platforms and not others.
