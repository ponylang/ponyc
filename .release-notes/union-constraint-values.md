## Fix valid values and calls rejected for a type parameter with a union constraint

When the constraint of a type parameter is a union of classes, primitives or actors, you can now use a value as that type parameter if it fits every type in the union. A new `C` fits both `C val` and `C iso`, but `ponyc` rejected this with "function body isn't the result type":

```pony
class C

primitive P[A: (C val | C iso)]
  fun f(): A => C

actor Main
  new create(env: Env) => P[C val].f()
```

That includes a type parameter that you narrow with an `iftype`:

```pony
class C

primitive P[A: C #any]
  fun f(c: C ref): String =>
    iftype A <: (C ref | C box) then
      let a: A = c
      "yes"
    else
      "no"
    end

actor Main
  new create(env: Env) => env.out.print(P[C box].f(C))
```

You can also call a `fun box` method when each type in the union is `trn`, `ref`, `val` or `box`. `ponyc` rejected the call to `g` here with "receiver type is not a subtype of target type":

```pony
class C
  fun box g(): U8 => 1

primitive P[A: (C trn | C val)]
  fun f(x: A): U8 => x.g()

actor Main
  new create(env: Env) => env.out.print(P[C val].f(C).string())
```

If the union has a `trn`, you can't call a `fun box` method on an `A` that you read from a field in a `fun box`, `fun val` or `fun trn` method. That includes the methods of a lambda or an object literal that captures the `A`. If every type in the union fits `C box`, assign the `A` to a `C box` first and call the method on that.

Because a value that fits every type in the union is now a subtype of the type parameter, some code that compiled before is an error:

- In a `match` on the value, a case for the type parameter always matches. An `else` or a later case after it can never run, and `ponyc` rejects it. Remove it.
- `as` can't convert the value to the type parameter. Use the value directly.

Before:

```pony
class C

primitive P[A: (C val | C iso)]
  fun f(c: C iso): String =>
    match consume c
    | let a: A => "matched"
    else
      "never"
    end

  fun g(c: C iso): A ? =>
    (consume c) as A
```

After:

```pony
class C

primitive P[A: (C val | C iso)]
  fun f(c: C iso): String =>
    match consume c
    | let a: A => "matched"
    end

  fun g(c: C iso): A =>
    consume c
```
