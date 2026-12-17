## Fix type argument inference choosing the wrong type when a type parameter has a default

When a type parameter has a default type argument, the compiler uses the default if the call's arguments fit it, and otherwise infers the type from the arguments. It could make the wrong choice when a call has more than one type parameter to infer, or when an argument is a numeric literal.

It could drop a default that the arguments fit:

```pony
interface val Wide
  fun has(): U8

primitive Item is Wide
  fun has(): U8 => 0

primitive Bar
  fun foo[A: Any val = Wide, B: Any val = U8](a: A, b: B) => None

actor Main
  new create(env: Env) =>
    Bar.foo(Item, U8(1))
```

`A` was inferred as `Item`, because of the argument for `b`. It is now `Wide`, the default. The same happened when one argument involves both type parameters, as with `x: (A, B)`.

It could also keep a default that the arguments don't fit, and then report an error. With `class C[A: Any #any = U8]` and `new create[M: Any #any](x: (A, M))`, the call `C((env, env))` now compiles with `A = Env`. A numeric literal could also cause an error: with `[A: Any val = Any val](a: A, b: A)`, passing `U8(1)` and `2` now compiles with `A = U8`.

A call that now uses the default can behave differently, for example if the method uses `iftype` or `match` on the type. Some calls that compiled before are now errors, because the default is wider than the type that was inferred. This happens when your code or another type parameter's constraint needs the narrower type, or when another argument does, such as the array literal `[2; 3]` or a lambda with no parameter types. Write the type arguments to fix it:

```pony
interface val Eats[T]
  fun eat(t: T)

primitive EatsItem is Eats[Item]
  fun eat(t: Item) => None

primitive Baz
  fun foo[A: Any val = Wide, B: Eats[A]](a: A, b: B) => None
```

Before:

```pony
Baz.foo(Item, EatsItem)
```

After:

```pony
Baz.foo[Item, EatsItem](Item, EatsItem)
```
