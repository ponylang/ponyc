## Report an error when `ponyc` can't decide which tuple of a union a bare lambda belongs to

A compiled program compares the type of a bare lambda in a tuple to find which tuple of a union the value matches. The garbage collector uses that tuple's capability for the object beside the lambda. Sometimes `ponyc` can't decide whether one bare lambda type is a subtype of another. One cause is a type whose methods use ever larger type arguments:

```pony
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type U is
  ( (@{(GrowTwo[U8]): None}, C ref)
  | (@{(GrowThree[U8]): None}, C tag)
  | None )
```

This union compiled, unless the program also had a lambda literal of one of these types. If the program got such a lambda from a C function and put it in the union, the garbage collector treated the `C` beside it as a `C tag`. The collector could then free the objects in the fields of a `C ref` that the program still held, and their `_final` ran too early.

`ponyc` now reports an error when a field or a parameter of a message has such a union as its type, even if the program never puts a lambda in it. The same error comes up for an array of such a union, if the program uses its elements or uses one of the tuple types somewhere else. A few unions that are safe get it too, if they also have an `Any iso` or an `Any trn` beside a bare lambda.

To avoid the error, give the object the same capability in each tuple, or use simpler types in the bare lambdas:

```pony
type U is
  ( (@{(GrowTwo[U8]): None}, C ref)
  | (@{(GrowThree[U8]): None}, C ref)
  | None )
```
