## Fix compile time doubling with each level of tuple nesting

Each level of nesting in a tuple doubled the code that the compiler generated for it. `((((U8, U8), U8), U8), U8)` has four levels. From about nine levels, each extra level at least doubled the time to compile the program. This happened even if the program never compared two tuples, and a `match` on such a tuple made it worse. A small program with 12 levels took about four minutes to compile.

The time no longer doubles with each level. The same program now compiles in about three seconds, and so does one with 16 levels.
