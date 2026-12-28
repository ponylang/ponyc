## Fix valid code being rejected in methods with an `iftype` guard

`ponyc` rejected a method with an `iftype` guard that compares two of the method's own type parameters, if one of them is the constraint of the other:

```pony
primitive P
  fun f[A: Any val, B: A](a: A, b: B): String iftype A <: B => "same"
  fun f[A: Any val, B: A](a: A, b: B): String => "other"

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8, U8](1, 2))
    env.out.print(P.f[(U8 | None), U8](1, 2))
```

The error was "type parameter constraint has no valid capability". The program compiles now, and prints `same` and `other`. You can also write a lambda, an object literal or a partial application in a method with a guard like that now, even if the type parameters are the class's. Inside of a lambda or an object literal there, and for a value that a partial application captures, you still can't use an `A` as a `B`, but the other conditions of the guard apply. A guard with a second condition on `B`, such as `iftype A <: B and B <: Stringable`, is still an error. Write that condition for `A` instead. It means the same, because `A` and `B` are the same type there.

In a method with an `or` guard, `ponyc` also rejected a type that names the type parameter in a type argument, where the expected type is a union with one member for each side of the `or`. In this method, `A` is `U8` or `U16`, so an `Array[A]` is always an `Array[U8]` or an `Array[U16]`:

```pony
primitive P[A: Any val]
  fun f(a: Array[A]): String iftype A <: U8 or A <: U16 =>
    let numbers: (Array[U8] | Array[U16]) = a
    match numbers
    | let x: Array[U8] => "U8"
    | let x: Array[U16] => "U16"
    end

  fun f(a: Array[A]): String => "other"
```

The error was "right side must be a subtype of left side". The method compiles now. It's still an error if you write the assignment in a lambda or an object literal inside of the method, or if a partial application there captures a value whose type is only valid because of the `or`.

`ponyc` also rejected some valid overrides where the constraint of a type parameter has a capability set, and the guard has one capability from that set, as in `A: C #read` and `iftype A <: C box`. The error was "type does not implement its provides list". Those compile now.

If you worked around the error for `or` guards with a `match` or an `as` on the `Array[A]` itself, code that compiled before can be an error now. One case for each side of the `or` covers everything, and an `as` to the union always succeeds:

- An `else` or another case after those never runs. The error is "match is exhaustive, the else clause is unreachable" or "match contains unreachable cases". Remove it.
- If every case returns, the code after the `match` never runs. The error is "unreachable code". Remove it.
- The result of the `match` can't be `None` anymore. If you assign it to a `var` without a type and assign `None` to that later, the error is "right side must be a subtype of left side". Give the `var` a type, such as `(String | None)`.
- An `as` to the union can't fail. The error is "Cannot cast to subtype". Assign the value instead, as in the example above.

Before:

```pony
  fun f(a: Array[A]): String iftype A <: U8 or A <: U16 =>
    match a
    | let x: Array[U8] => "U8"
    | let x: Array[U16] => "U16"
    else
      "never"
    end
```

After:

```pony
  fun f(a: Array[A]): String iftype A <: U8 or A <: U16 =>
    match a
    | let x: Array[U8] => "U8"
    | let x: Array[U16] => "U16"
    end
```
