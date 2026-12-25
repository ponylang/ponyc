## Fix matches that could give two `iso` references to one object

A match can't tell a `Source[C iso]` from a `Source[C iso^]`, because a `^` in a type argument doesn't exist at run time. `ponyc` treated the two as different types when the `^` was in a definition, such as the trait that a class provides or the parameter of a method:

```pony
class C

trait Source[A]
  fun name(): String

class Cell is Source[C iso^]
  fun name(): String => "cell"

class Tank is Source[C iso]
  fun name(): String => "tank"

primitive Example
  fun apply(x: (Cell | Tank)): String =>
    match x
    | let s: Source[C iso] => s.name()
    else
      "none"
    end
```

A `Cell` isn't a `Source[C iso]`, so it had to go to the `else`. It did, until some other part of the program used a `Source[C iso^]`. Then the first case took it. With a method that takes or returns an `A`, a match like that could give you two `iso` references to one object.

You now get the error "this capture violates capabilities" for such a match or `as`. To fix it, write the type argument the same way in the definition and in the match. Both classes are then a `Source[C iso]`, so the `else` has to go too:

```pony
class Cell is Source[C iso]
  fun name(): String => "cell"

primitive Example
  fun apply(x: (Cell | Tank)): String =>
    match x
    | let s: Source[C iso] => s.name()
    end
```

You can also keep the definitions and match on `Cell` and `Tank` instead of `Source[C iso]`.

It's also an error now when a guarded case can keep a reference to an object that a later case takes as `iso` or `trn`, and a `^` in a definition hid that both cases can take the object. If the guard only reads the object, move its test to an `if` in one case body.

In a generic method, `ponyc` can leave out an unsafe case instead of giving an error, when that case couldn't take any other value. The value then goes to the next case or to the `else`. Calls whose type arguments differ only in a `^` share one copy of the method, so the case is left out for all of them, also for a call where it is safe. Such a program still compiles, but can take another case than before.

`ponyc` can't always compare two types with and without each `^` when their type arguments have more than 8 `iso` or `trn` types together, or a recursive type alias that holds one. You can then get an error for a match that's safe, or for a value that the garbage collector has to trace, even if your code has no `^`. Use simpler types there.

Some valid matches compile now. With `class Cell is Source[C iso^]`, matching a `Source[C iso]` with `Cell` gave the error "this pattern can never match". This works only for a class or trait without type arguments. With `class Cell[X] is Source[C iso^]`, matching a `(Cell[U8] | Source[C iso])` with `Cell[U8]` is an error now. There, write the type argument the same way in the definition and in the match.

A type alias now gives the same result as the type it stands for. With `type Iso is C iso^`, a pattern that can never match, such as `G[C iso!]` for a `G[Iso]`, is an error now, as it already was for a `G[C iso^]`.
