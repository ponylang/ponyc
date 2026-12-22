## Speed up parsing

`ponyc` spends less time parsing. In our measurements, parsing an empty program and the `builtin` package takes about 45% less CPU time. Parsing is a small part of a compile, so you won't see much of a difference overall. Compiling an empty program up to and including type checking takes about 4% less CPU time.
