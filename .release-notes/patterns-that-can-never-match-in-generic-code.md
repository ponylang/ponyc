## Reject more patterns that can never match in generic code

`ponyc` reports a pattern that can never match, but it missed some in generic code. It didn't compare the capability that a method needs for its receiver. In this program, `f` of `C` needs a `ref`, and `f` of `HasF` only has a `box`. So a `C[A]` is never a `HasF[A]`, whatever `A` is:

```pony
interface HasF[X]
  fun f(x: X)

class C[A]
  fun ref f(x: A) => None

class Example[A]
  fun g(c: C[A]) =>
    match c
    | let i: HasF[A] box => None
    end
```

It also missed a type argument with another capability, when that type argument has a type parameter in it. A `Pair[A, Box[A] iso]` is never a `Pair[U8, Box[U8] val]`:

```pony
class Box[X]
class Pair[X, Y]

class Example[A]
  fun f(p: Pair[A, Box[A] iso]) =>
    match p
    | let q: Pair[U8, Box[U8] val] => None
    end
```

Both now fail with "this pattern can never match". The case was never chosen when the program ran, so you can remove it.
