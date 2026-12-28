## Fix the type of a call that selects an `iftype` specialization

When a call selects a method with an `iftype` guard, the call has the result type of that method. `ponyc` often gave it the type of the default method instead, if the guard was about the method's own type parameters or mentioned `this`, or if the call was in generic code and the guard depended on a type parameter of that code:

```pony
primitive Digit
  fun apply[A: Any val](a: A): U8 iftype A <: U8 => a
  fun apply[A: Any val](a: A): (U8 | String) => "not a U8"

actor Main
  new create(env: Env) =>
    let x: U8 = Digit[U8](3)
    env.out.print(x.string())
```

The error was "right side must be a subtype of left side". The program compiles now and prints `3`. `Digit(U8(3))`, where `ponyc` infers the type argument, has the type `U8` too.

Such a call also needs a `?` only if the method that it selects is partial. If you wrote a `?` because the default method is partial, it's an error now: "call is partial but the method is not". Remove the `?`, and the `try` too if nothing else in it can raise an error.

Before:

```pony
primitive Parse
  fun apply[A: Any val](s: String): U8 ? => s(0)?
  fun apply[A: Any val](s: String): U8 iftype A <: None => 0

actor Main
  new create(env: Env) =>
    try env.out.print(Parse[None]("x")?.string()) end
```

After:

```pony
actor Main
  new create(env: Env) =>
    env.out.print(Parse[None]("x").string())
```

If the call is a partial operator such as `-?`, call the method by its name instead: change `x -? y` to `x.sub_partial(y)`. Without the `?`, `x - y` calls `sub`.

A call that selects a method with an `iftype` guard can also leave out an argument if only that method has a default for it. That doesn't work if the guard mentions `this`.

A `match` on such a call can't have a case or an `else` for a type that only the default method returns. `match Digit[U8](3)` with a case for `String` is an error now: "this pattern can never match". An `else` that can't run is an error too: "match is exhaustive, the else clause is unreachable". Remove the case or the `else`.

An `as` to the type that the call now has is an error too, such as `Digit[U8](3) as U8`: "Cannot cast to same type". Remove the `as`, and the `try` if nothing else in it can raise an error.

`addressof` of such a method has the result type of the selected method too. If you pass it to a C function, the callback's type in the `use` declaration needs that result type.

If you leave out the type of a variable, it now has the type of the selected method. That can be narrower, or have another capability. For example, if the default method returns a `Foo box` and the selected one returns a `Foo iso^`, the variable is a `Foo iso` now, and you can't use it where you need a `Foo box` without consuming it. If you need the type of the default method, write it, such as `var x: (U8 | String) = Digit[U8](3)`.

A call on an `iso` or a `trn` can become an error if the default method returns a sendable type, such as `Any tag`, and the selected method doesn't, such as `B ref`. Unless you consume the variable, `ponyc` only allows such a call if the result is sendable. Writing the type of the variable doesn't help here. Consume the variable for the call, or return a sendable type from the method with the guard.

If the guard mentions `this`, some calls still have the type of the default method. One is a call on a field in a `fun box`, if the guard holds for some capabilities of the object and not for others. The other is a call in generic code, if the receiver's type is a type parameter that an `iftype` narrows, or whose constraint is a union or an intersection. If you know the concrete type there, assign the value to a variable of that type first, and call the method on the variable.

`ponyc` also limits how long it checks a guard to find the type of a call. If the check goes over the limit, the call still has the type of the default method. This can happen when the guard checks a type against an interface, and a dozen or more classes and as many interfaces name each other in their methods. This changes only the type of the call, not the method that runs.
