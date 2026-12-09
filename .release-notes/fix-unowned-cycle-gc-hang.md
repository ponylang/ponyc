## Fix garbage collection that never finished on a reference cycle through memory Pony didn't allocate

When a reference cycle ran through memory that Pony didn't allocate, garbage collection never finished and the program hung. For example, a `struct` whose memory came from C over FFI, with a field that pointed back at the same struct, made the next garbage collection of an actor that held it hang. Sending such a struct in a message hung in the same way. Both now finish.
