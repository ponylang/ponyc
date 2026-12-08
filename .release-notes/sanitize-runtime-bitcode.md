## Sanitizers now check the Pony runtime in compiled programs

ponyc merges its runtime into every program it compiles. In a ponyc built with `address_sanitizer`, `thread_sanitizer`, or `undefined_behavior_sanitizer`, that runtime was built without the sanitizers, so the sanitizers checked none of the runtime's code in those programs. ThreadSanitizer also had no record of the runtime's synchronization, so it reported false data races in Pony programs.

The runtime that a sanitizer build of ponyc merges into programs is now built with the same sanitizers as ponyc. The sanitizers now check the runtime's code in your programs, and those programs run slower than before. ThreadSanitizer no longer reports the false data races. It does report two kinds of data race in the runtime itself, which [#7353](https://github.com/ponylang/ponyc/issues/7353) and [#7354](https://github.com/ponylang/ponyc/issues/7354) track.
