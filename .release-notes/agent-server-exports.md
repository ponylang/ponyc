## Fix `pony-agent-server` exporting the types of object literals and lambdas

The compiler makes a type for each object literal, lambda and lambda type. The `exports` query of `pony-agent-server` listed these types with names such as `$1$0`, which you can't write in a program. They aren't in the list any more.
