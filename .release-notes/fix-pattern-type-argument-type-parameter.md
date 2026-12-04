## Fix false "this pattern can never match" for type arguments that hold type parameters

In generic code, `ponyc` rejected some match patterns with "this pattern can never match", although some choice of type arguments for the type parameters makes the pattern match. These cases are fixed:

`ponyc` rejected a pattern such as `Box[Bar[A]]` against an operand `Box[X]` when `X` is a type parameter and `Bar[A]` can satisfy `X`'s constraint for some `A`. This happened when the constraint is an interface that `Bar[A]` provides only for some `A` (`X: HasM`), a generic trait that `Bar` provides (`X: Tr[U32]` with `class Bar[T] is Tr[T]`), `Bar` itself (`X: Bar[U32]`), or a union or intersection of these.

```pony
interface HasM
  fun m(): U32 ?

class Bar[T]
  fun m(): T ? => error

class Box[T]

primitive P
  fun test[X: HasM, A](b: Box[X]): Bool =>
    match b
    | let x: Box[Bar[A]] => true  // Before: "this pattern can never match"
    else
      false
    end
```

A pattern type argument that is an intersection with an unconstrained type parameter, such as `(A & Empty)` in `Box[(A & Empty)]`, was rejected against a concrete operand type argument, such as `C` in `Box[C]`. An unconstrained type parameter can be any type, so with `A = C` the pattern matches. The same error is fixed for a constrained type parameter in the intersection, such as `X` in `Box[(X & Empty)]` with `X: HasM`, when the operand's type argument holds a type parameter that could satisfy the constraint, such as `Box[Bar[T]]`.

Against an interface constraint, `ponyc` no longer reports some patterns that can never match, such as `Box[Bar2[A]]` against `Box[X]` with `X: HasM` when `Bar2` has no `m`. Those patterns now compile and never match at run time.

`ponyc` also crashed with a stack overflow on some patterns whose type arguments tie type parameters to each other, such as `Foo[A, B, A]` against `Foo[Bar[B], Bar[A], B]` or against `Foo[(B | U8), (A | U8), U16]`. It now reports "this pattern can never match".
