## Fix pony-lsp and pony-lint ignoring some specialized methods

If a class specialized a method of a trait in another file, `pony-lsp` ignored the code of the version in the class:

```pony
// sized.pony
trait Sized[A]
  fun kind(): String => "any"
```

```pony
// main.pony
class Box2[A] is Sized[A]
  fun kind(): String iftype A <: U8 => Names.byte()

primitive Names
  fun byte(): String => "byte"
```

If you renamed `byte`, the call in `kind` kept the old name, and the program didn't compile anymore. If you renamed `kind` in the trait, the version in the class kept the old name. Find references, document highlight and incoming calls left out the code of the version in the class, and the class didn't fold completely.

It was the same if the class had the version without the `iftype`, and got the other one from the trait. Now all of this works for both versions.

`pony-lint` ignored these methods in its `safety/exhaustive-match` rule. It now checks them, so you can get new errors.

If you use the `pony_compiler` library, `AST.visit` now visits the versions of a specialized method that are written in the visited file, even if the `TK_METHODGROUP` with the versions has a position in another file. The visitor doesn't get such a group.
