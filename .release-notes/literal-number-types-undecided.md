## Report an error if a number literal could have a type that `ponyc` can't check

A number literal takes the one number type that fits where you use it. For some types `ponyc` can't tell if a number fits, because the check would never end. That's the case for an interface with a method whose result is a larger version of the interface:

```pony
interface val Nested[T: Any #any]
  fun add(y: U8): Nested[Nested[T]]

primitive P
  fun f(): (Nested[None] | U16) => 1
```

`U8` has an `add` that takes a `U8`, so it could be a `Nested[None]` too. Then there would be two possible types for the `1`. `ponyc` ignored that and made it a `U16`. Now you get an error, and you have to write the type:

```pony
interface val Nested[T: Any #any]
  fun add(y: U8): Nested[Nested[T]]

primitive P
  fun f(): (Nested[None] | U16) => U16(1)
```

The same goes for a literal in a branch of an `iftype`, even if another branch has a number type. It also goes for a literal that would get the type of a type parameter whose constraint has a type like `Nested[None]` in it, unless some number type fits the constraint for certain. A literal like `1.5` also needs a type parameter that can't be an integer type, and you get the error if `ponyc` can't tell.

In an `if`, `match`, `try` or loop, a literal takes its type from the other values first. If one of those has a type like `Nested[None]`, and nothing closer to the literal gives it a type, you get the error too. That's so even if only one number type fits the type that you declared.
