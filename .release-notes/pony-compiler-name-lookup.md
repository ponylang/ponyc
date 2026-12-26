## Fix a crash when actors use the same program with `pony_compiler`

With `pony_compiler`, several actors can have the same `Program`. They couldn't read it at the same time, though. Your program could crash if they looked up names that the program doesn't have, with `AST.find_in_scope`, `AST.get`, or `Program.apply`. The same goes for `AST.has_annotation`, which `AST.visit` uses, and for `AST.type_string`, `AST.ast_type_string` and `AST.get_print`.

Actors can now do all of these at the same time.
