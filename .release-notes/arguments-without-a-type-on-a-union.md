## Give an argument on a union a type that all members take

Some arguments take their type from the method that you call. Examples are `[]`, `1`, a lambda such as `{(n) => n}`, and a partial application such as `h~run()`. On a union, the methods of the members can take different types. `ponyc` then used the type of one of them, and which one could depend on the order of the members. Now such an argument gets a type that is valid for all members. If there is none, the call is an error.

```pony
interface val W
  fun area(width: U32, height: U32): U32

interface val H
  fun area(height: U32, width: U32): U32

interface val A
  fun draw(shapes: (Array[W] val | None)): None
  fun a(): None

interface val B
  fun draw(shapes: (Array[H] val | None)): None
  fun b(): None

primitive P
  fun apply(x: (A | B)) =>
    x.draw([])
```

This compiled, although `A` takes an `Array[W] val` and `B` takes an `Array[H] val`. The whole type of the parameter counts. So if `A` takes a `(U8 | Array[W] val)` and `B` takes a `(U8 | Array[H] val)`, a call with `1` is an error too.

To fix the error, give the argument a type of its own:

- For an array, write the type of the elements, as in `x.draw([as W: ])`.
- For a number, write its type, as in `U8(1)`.
- For a lambda, write all of its types and capabilities, as in `{box(n: U8): U8 => n} val`.
- For a partial application, assign it to a variable with a type first, as in `let f: {(U8): U8} val = h~run()`.

Some valid calls that were errors compile now. That happens if the members' methods agree on the type of a lambda or an array, but also take other types that no value has in common, such as a `String ref` and a `String val`.
