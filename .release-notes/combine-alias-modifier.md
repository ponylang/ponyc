## Combine a bare `!` or `^` on a type alias with the modifier in its body

A `!` or `^` written on a type alias without a capability replaced a `!` or `^` written in the alias's body. With `type S is String iso^`, `S!` was `String iso!`, while aliasing a `String iso^` value gives a `String iso`. A bare `!` or `^` on a type alias now applies to the alias's expansion as a whole, the same as aliasing or consuming a value of that type does: `S!` is `String iso`, and with `type A is String iso!`, `A^` is `String iso!`.

Code that relied on the old types can fail to compile:

```pony
type S is String iso^

primitive P
  // Compiled before, because S! was String iso!. Now rejected, because S! is
  // String iso and a String tag isn't one.
  fun f(x: String tag): S! => x
```

The same applies to an alias reference with a bare `!` or `^` inside another alias's body, when a capability reaches it. With `type W is (S! | Array[U8] iso)`, `W iso` was `(String iso! | Array[U8] iso)`, and is now `(String iso | Array[U8] iso)`.

A `!` or `^` written together with a capability still replaces the modifier in the body, so `S iso!` is `String iso!`. Where the alias's body has a single capability, write it with the modifier to keep the old type; otherwise, write the type out.
