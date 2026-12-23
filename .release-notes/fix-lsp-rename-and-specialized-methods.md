## Fix pony-lsp rename overwriting code and missing methods

Rename in pony-lsp could change code that isn't the name. If you renamed a constructor `create`, each `Foo(1)` was replaced with the new name. It was the same for `apply` in `foo(1)`, for `update`, for operator methods such as `add` in `a + b`, and for methods that `for` and `with` call. If you renamed a specialized method (one with an `iftype` guard) from a place where it's called, most of the type was replaced. If you renamed a type parameter, the names of some methods and variables could change too.

Rename now only changes places that have the old name in the source. If you rename a method like `create`, a call like `Foo(1)` stays as it is, and you have to change it yourself. The compiler usually reports these calls. It doesn't if the type gets another method with the old name, like the `eq` from `Equatable`. If pony-lsp can't find a declaration with the name in the source, you get an error.

Rename also missed some places. Now it finds all versions of a specialized method, unless they are in two files. It finds the declaration of a method that a type inherits, and variables in `for`, `with` and `match`. Find references and document highlight had the same problems. For a call like `a + b`, they now show the operator. Go to definition on a call to a specialized method now shows every version.

All versions of a specialized method were missing from the outline and the workspace symbols, and you couldn't fold them. Now each version is there and has a fold.

A call to a specialized method wasn't in the outgoing calls of the method that made it, and only the first version listed its callers. Now the outgoing calls have every version, and every version lists its callers. You can also open the call hierarchy from a call to a specialized method.
