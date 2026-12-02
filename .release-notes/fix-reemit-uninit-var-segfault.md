## Fix compiler crash on uninitialized var in while conditions, tuple destructuring, and tuple matches

Previously, `ponyc` crashed with a segmentation fault when an uninitialized `var` declaration (such as `var x: U32`) appeared in a `while` condition, in the receiver expression of a union-of-tuples destructuring assignment, or in a value pattern of a tuple match against a union, intersection, or interface value (such as `Any`).

`ponyc` now compiles these expressions.
