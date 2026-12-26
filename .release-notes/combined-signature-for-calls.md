## Use the methods of all members for a call on a union or an intersection

When you called a method on an intersection like `(A & B)`, `ponyc` picked one of the members' methods, and often just the first one. Which calls compiled, and what type they returned, could change when you swapped the members. For a union, one member's method had to fit all the others.

A call now uses the methods of all the members. The order only makes a difference when the members' methods take a different number of parameters, when a partial application such as `x~f()` leaves out an argument, or when a `\noalloc\` method calls a behaviour through one of them.

On an intersection, an argument has to fit the parameter of at least one member. Both of these calls used to be errors, because each one only looked at the first member:

```pony
interface A
  fun f(x: U8): String
interface B
  fun f(x: U16): String
  fun b(): None

primitive P
  fun f(x: (A box & B box), n: U16): String => x.f(n)
  fun g(x: (B box & A box), n: U8): String => x.f(n)
```

On a union, an argument has to fit every member's parameter, and the call returns the types of all the members. This used to be an error too:

```pony
interface Reader
  fun get(): (String | None)
interface Counter
  fun get(): (U8 | None)
  fun count(): U8

primitive P
  fun f(x: (Reader box | Counter box)): (String | U8 | None) => x.get()
```

This also fixes a way to change an immutable object. With a constraint like `X: (A ref | B ref)`, a call on a `box` view of an `X` could return an `S ref`, even though `B`'s method returns a `this->S ref`. If the object was a `val`, you could then change its `S`. That's an error now.

Some calls that compiled before are errors now:

- **Arguments that get their type from the parameter.** With `A` and `B` as above, `x.f(1)` doesn't say whether `1` is a `U8` or a `U16`. The same goes for array literals, and for lambdas with a parameter that has no type.
- **Named arguments.** The members have to agree on which parameter has the name.
- **Results that don't go together.** If one member returns a `USize` and another one a `U8`, no method can return both. The same goes for a type parameter `X` and an unrelated type, because `X` can't be part of an intersection type. This also applies to the `eq` methods of a value that you use as a pattern in a `match`. And two tuples only go together if each pair of elements does.
- **Type parameters.** The members' methods need the same number of type parameters, and the call needs the same type arguments for all of them. If the members have different defaults, write the type arguments.
- **A `?` that isn't needed.** A call on an intersection can't raise an error if one of the members' methods isn't partial, so it can't have a `?`.
- **An `else` that isn't needed.** A call on an intersection can return a more specific type than before. If a `match` on the result now covers all of it, its `else` is unreachable, and you have to remove it.
- **Intersections in a union.** In `((A & B) | C)`, if `B`'s method can't take the call's type arguments, its result doesn't make the call's result narrower anymore.
- **Bare functions.** The members' methods need the same number of parameters.

Only the methods that the receiver can call count.

A partial application that leaves out an argument can also use another default than before. That happens if a union is in an intersection, or an intersection is in a union, and their members have different default arguments. If none of the methods is more specific than the others, write the argument to be sure which value it passes.

`addressof x.m` gives C a function with the new signature. If `x` is a union or an intersection, check that the C function calls it with those types. With `A` and `B` as above, `addressof x.f` used to take a number. Now it takes a `(U8 | U16)`, which is a pointer to an object in C.

Before:

```pony
primitive P
  fun f(x: (A box & B box)): String => x.f(1)
```

After:

```pony
primitive P
  fun f(x: (A box & B box)): String => x.f(U8(1))
```
