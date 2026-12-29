## Check each branch of an `iftype` argument in a call on an `iso`

A call on an `iso` or a `trn` receiver can only take arguments that are safe to write into the receiver. If an argument was an `iftype`, `ponyc` could accept it when only the type of all the branches together was safe. Now each branch has to be safe on its own. The same goes for the arguments of a constructor whose result gets recovered, and for a call in a `recover` on a receiver from outside of it.

Before, this compiled, because a `Foo ref` and a `Foo tag` together are a `Foo tag`:

```pony
class Bar
  fun ref put(x: Foo tag) => None

primitive P
  fun f[A: Any val](b: Bar iso, p: Foo ref, q: Foo tag) =>
    b.put(iftype A <: U8 then p else q end)
```

Now it's an error, the same as `b.put(p)`. Give the value a type first:

```pony
primitive P
  fun f[A: Any val](b: Bar iso, p: Foo ref, q: Foo tag) =>
    let x: Foo tag = iftype A <: U8 then p else q end
    b.put(x)
```

For an `if`, a `match` or another control flow expression, it's still enough if the type of all its branches together is safe. The same goes for an `iftype` that is an element of a tuple, like `(iftype A <: U8 then p else q end, 1)`. If the branches of an `iftype` are tuples, each of them has to be safe.
