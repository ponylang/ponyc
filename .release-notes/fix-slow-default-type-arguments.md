## Fix slow compilation of type aliases whose default type arguments repeat

The default type argument of a type parameter in a type alias can use the type parameters before it, and more than one default can use the same type parameter:

```pony
interface I

type D[P0, P1 = P0, P2 = (P0 & P1), P3 = (P1 & P2), P4 = (P2 & P3)] is P4
// and so on

class N[A: D[I]]

actor Main
  new create(env: Env) =>
    N[I]
```

When the constraint of a type parameter used such an alias, the time to compile the program grew exponentially with the number of defaults. With 22 defaults, `ponyc` took half a minute to check a small program like this. Now it takes about a second, even with 60.

The same happened with a chain of aliases where each default uses the alias before it more than once, like `type D1[X, Y = (D0[X] & D0[X])] is Y`.
