## Fix pony-lsp leaving out parts of types and signatures

Hover and signature help in pony-lsp left out some parts of types and signatures. They now show them:

- The left side of a viewpoint type, if it's `this` or a type parameter. `Array.apply` looked like it returned an `A`. It returns a `this->A`.
- `^` and `!`. A method that returns a `String iso^` looked like it returned a `String iso`.
- The capability set in a constraint. `Any #read` was shown as `Any`.
- The `?` of a partial method or constructor, and the `@` of a bare function.

They also no longer show two things that aren't in your code. The type parameter in `class Array[A]` was shown as `[A: A]`, and lambda types had a list of type arguments at the end.
