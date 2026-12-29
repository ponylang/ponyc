## Fix wrong capabilities for a type parameter with an `&` in its constraint

A type argument has to meet both sides of an `&` in a constraint. So with `[A: (Named tag & Sized #send)]`, `A` can only be a `tag`. `ponyc` accepted only a `tag` as the type argument, but in the method it treated `A` as if it could be an `iso` or a `val` too. This gave errors for valid code. Both assignments in this program were errors, and compile now:

```pony
interface Named
interface Sized

primitive P
  fun f[A: (Named tag & Sized #send)](x: A) =>
    let a: A = x
    let b: A = x

actor Main
  new create(env: Env) =>
    P.f[String tag]("hi")
```

The same goes for an `&` in an `iftype` condition or in the guard of a method.

If the two sides have no capability in common, the constraint or condition is now the error "type parameter constraint has no valid capability". Examples are `(Named tag & Sized #read)` and `(Named val & Sized box)`. You could use a constraint like the second one before, with a `val` as the type argument. A type argument now needs the exact capability of each side, as "Require an exact capability for a concrete capability constraint" explains, so nothing can meet it. Give both sides a capability that they can share. For a type parameter that should be a `val`:

Before:

```pony
primitive Show
  fun apply[A: (Named val & Sized box)](a: A): Named val => a
```

After:

```pony
primitive Show
  fun apply[A: (Named val & Sized val)](a: A): Named val => a
```

A type without a capability has its default one, so the capabilities can differ without showing it. `Stringable` is a `box` by default and `Any` is a `tag`, so `(Stringable & Any)` is this error too. Write `(Stringable val & Any val)`.

A type parameter in an `&` counts with the capabilities that it has at that place. So inside `iftype B <: Named val`, the condition `A <: (B & Sized box)` is still an error.

An `iftype` whose own condition is fine, but that no type argument can meet because of the constraint of the type parameter on its left side or an `iftype` around it, isn't an error. Some of these were, such as this one:

```pony
primitive P
  fun f[A: String val](a: A) =>
    iftype A <: String ref then
      let b: A = a
    end
```
