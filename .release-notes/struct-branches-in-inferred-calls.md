## Fix struct constructor calls not being recovered in the branches of an argument of a generic call

`ponyc` now recovers a struct's constructor call in a branch of a control flow expression, also if the expression is an argument of a call that infers its type arguments. `Pointer` is a struct too. Before, this program was an error:

```pony
primitive P
  fun take[A](x: A, y: Pointer[A] val) => None

  fun f(c: Bool, p: Pointer[U8] val) =>
    take(U8(1), if c then Pointer[U8] else p end)
```

You no longer need to write `recover Pointer[U8] end` in the branch of such a call. The type argument still has to come from another argument or from a default. If nothing else gives it, write the `recover`: `ponyc` can infer the type argument from `if c then recover Pointer[U8] end else p end`, but not from `if c then Pointer[U8] else p end`. With an `if`, you also still need the `recover` when the parameter is a `box`, in a partial application, and in a call on an `iso`, the same as with written type arguments.
