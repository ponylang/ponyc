## Fix duplicate scope errors in lambdas and object literals

Previously, when code inside a lambda, bare lambda, or object literal had a scoping error (such as redeclaring a local variable or writing an `iftype` whose subtype is not a type parameter), ponyc reported that error twice and also reported a false `can't reuse name` error for a method on the literal (such as a lambda's `apply`). When an implicit capture of a name inside a lambda or object literal failed (such as referencing an undefined variable or reading a field through a `tag` receiver), ponyc also reported a follow-on `can't find declaration` error for that name.

ponyc now reports each scoping or capture error in a lambda or object literal once, without the false method-name error or follow-on declaration error.
