## Fix a type parameter being accepted outside its constraint

When a generic type refers to itself, it can pass on its own type parameters. `ponyc` didn't check the constraint of a type parameter that you pass for itself. That's wrong if the constraint names another type parameter, and that one gets a different type argument:

```pony
interface Fmt[A]
  fun fmt(a: A): String

class T[X, F: Fmt[X] val]
  fun apply(f: F, x: X): String => f.fmt(consume x)

  // F is a Fmt[X], not a Fmt[U64].
  fun wrong(f: F): String => T[U64, F](f, 42)
```

This program compiled, and `f.fmt` could get a `U64` where it needs another type. With a class as `X`, that could crash the program.

It's an error now: "type argument is outside its constraint". Pass a type that fits the constraint, or `T[X, F]`.
