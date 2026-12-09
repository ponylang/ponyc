## Fix the recursive type alias check

The check that decides whether a recursive type alias is valid rejected some valid aliases, accepted some invalid ones, and let several shapes through that then crashed or hung the compiler. It now checks each recursive alias as if every helper alias it uses were written out in full, so factoring part of an alias into a helper alias no longer changes whether it compiles.

These aliases are valid and now compile. Before, they were rejected with "can't be infinitely recursive":

```pony
type W[X] is (X | U32)
type G[X] is Array[W[X]]
type T is (None | G[T])        // T is (None | Array[(T | U32)])

type R[X, Y] is (None | X | Array[R[Y, X]])
type T2 is R[U32, T2]

type Phantom[X] is U32
type T3 is (Phantom[T3] | Array[T3])   // T3 is (U32 | Array[T3])
```

A recursive alias needs a base case: a union with a member that depends on the alias and a member that doesn't. These aliases have none, and they are now errors. Before, they were accepted:

```pony
type W[X] is (X | Array[X])
type Bad1 is Array[W[Bad1]]           // Array[(Bad1 | Array[Bad1])]

type Drop[X, Y] is Array[X]
type Bad2 is Drop[Bad2, (None | U32)] // Array[Bad2]

type Bad3 is (Array[Bad3], (U8 | None))

type G[X] is Array[(X | Array[X])]
type Bad4 is G[Bad4]                  // Array[(Bad4 | Array[Bad4])]
```

To fix one, add a non-recursive alternative where the recursion happens, for example `type Ok is (None | Array[W[Ok]])` instead of `Bad1`.

This alias crashed the compiler. It now gets the "can't be infinitely recursive" error:

```pony
type Wrap[X] is (X | U32)
type F[X] is Wrap[Wrap[X]]
type Bad5 is F[Bad5]                  // ((Bad5 | U32) | U32)
```

A recursive alias whose type arguments grow at each level of the recursion is now an error at its declaration:

```pony
type L[X] is (None | X | Array[L[Array[X]]])
```

`L[U8]` contains `L[Array[U8]]`, which contains `L[Array[Array[U8]]]`, without end. Before, the declaration was accepted, and a program that used `L` either failed during reachability analysis after tens of seconds with "reached the maximum type instantiation depth of 128 during reachability analysis", or kept running in reachability analysis without finishing. The error now points at the type argument that grows and names its type parameter. These type arguments don't grow and are fine: the type parameter itself, with or without a capability or `^`/`!`; a renaming alias of it such as `Id[X]` with `type Id[X] is X`, written without a capability or `^`/`!`; a type that doesn't contain a type parameter; and a larger type that feeds a different type parameter and never comes back, as in `type P[X, Y] is (None | Array[P[X, Array[X]]])`.

A recursive alias that passes a renaming alias of its type parameter to itself also compiles now. Before, a use of `type Id[X] is X` with `type L[X] is (None | Array[Id[L[Id[X]]]])` failed with "type argument is outside its constraint".
