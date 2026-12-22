## Fix spurious viewpoint errors from captures, partial applications, and default type arguments

Some programs were rejected with `only 'this', refcaps, and type parameters can be viewpoints` even though they wrote no such viewpoint. The error pointed at a type that was correct. It happened when:

- A lambda, an object literal, or a partial application captured a value read from an object with a type parameter as its type argument, such as an element of a `ReadSeq[T]`.
- A partial application used a method with `this->` in a parameter or result type, on a receiver such as `Cell[A] box` where `A` is a type parameter.
- A type parameter had a default such as `B = T->A`, and `T` was a class type or a type alias of one. `T` could come from a type argument, as in `C[A, Foo box]`, or from its own default.

For example, this was rejected:

```pony
interface Getter[T]
  fun apply(): box->T

primitive First
  fun apply[T](xs: ReadSeq[T]): Getter[T] ? =>
    let x = xs(0)?
    object
      fun apply(): box->T => x
    end
```

```
Error:
main.pony:5:20: only 'this', refcaps, and type parameters can be viewpoints
  fun apply[T](xs: ReadSeq[T]): Getter[T] ? =>
                   ^
Error:
main.pony:5:20: only 'this', refcaps, and type parameters can be viewpoints
  fun apply[T](xs: ReadSeq[T]): Getter[T] ? =>
                   ^
```

For this program, the workaround was to write the local's type, as in `let x: box->T = xs(0)?`. The program now compiles without it. A captured value read from a `val` object, such as an element of a `ReadSeq[T] val`, can still need its type written.
