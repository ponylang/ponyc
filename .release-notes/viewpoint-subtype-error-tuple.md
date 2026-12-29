## Stop printing tuples the program doesn't contain in viewpoint subtype errors

Previously, when a subtype or constraint check failed on a viewpoint involving `this` or a type parameter with a capability set (such as `Cell[A #read] box->A #read` against `val->A #read`), `ponyc` printed a tuple with one element per capability that did not appear in the program and reported that it was not a pairwise subtype. `ponyc` now reports the first failing instantiation directly against the original types.
