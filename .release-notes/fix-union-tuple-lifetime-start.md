## Fix miscompilation when destructuring a union of tuples or matching a tuple

In optimized builds, `ponyc` could miscompile code that destructured a union of tuples into newly declared or previously consumed local variables, causing wrong values or crashes at runtime. The same miscompilation could happen when a left-hand-side receiver expression in that destructuring consumed a local variable, or when matching a tuple pattern against a union, intersection, or interface value (such as `Any`) and capturing elements into local variables.

`ponyc` now compiles these union-of-tuples destructuring assignments and tuple pattern matches accurately under optimization.
