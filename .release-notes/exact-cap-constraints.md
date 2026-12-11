## Require an exact capability for a concrete capability constraint

A type parameter constraint with a concrete capability, such as `[A: String box]` or `[A: String tag]`, accepted any type argument whose capability was a subtype of it. Generic code relies on that capability for aliasing and sendability, which capability subtyping doesn't keep: a `trn` aliases as `box`, not `trn`, and a `ref` isn't sendable although it's a subtype of `tag`. Programs could send a `String ref` to another actor or mutate a `String val`:

```pony
class Holder[A: String box]
  var x: A
  var y: A
  new create(a: A) =>
    x = a
    y = a

actor Main
  new create(env: Env) =>
    let s: String trn = recover trn String .> append("hello") end
    let h = Holder[String trn](consume s)
    let v: String val = (h.x = recover trn String end)
    h.y.append(" mutated")
    env.out.print(v)
```

This printed `hello mutated`. A concrete capability constraint now requires that exact capability, so `Holder[String trn]` is a compile error. To accept several capabilities, use a capability set such as `#read`, `#send`, `#share`, `#alias` or `#any`.

A constraint that names a type without a capability uses that type's default capability, so this change applies to it too. `[A: Stringable]` means `[A: Stringable box]`, so `Foo[String]` is now an error, because `String` is `String val`. `[A: Any]` means `[A: Any tag]`, so `Foo[String ref]` is now an error. Each member of a union type argument needs the exact capability: `(String box | None)` doesn't satisfy `[A: Any box]`, because `None` is `None val`.

When `ponyc` infers a type argument from a call's arguments and the inferred type doesn't satisfy the constraint, it now widens the type argument's capability to the most specific capability that the argument fits and that satisfies the constraint. With `fun take_box[A: String box](s: A)`, `ponyc` infers `A = String box` for `take_box(r)` with a `String ref`, so the call still compiles. With `[A: String tag]`, `ponyc` infers `A = String tag` for a `String ref` argument. Inference doesn't widen a type argument that comes from inside another type, such as `Array[A]`, from a tuple argument, from a constraint that names a later type parameter, or when no single capability is the most specific, such as a `String iso^` for `[A: String #read]`, which fits both `String ref` and `String val`.

A widened type argument is the one the call uses. With `fun id[A: String box](s: A): A`, `id(v)` for a `String val` returns a `String box`, so `let s: String val = id(v)` is now an error. In a method with `[A: String box]` that is called with a `String ref`, `iftype A <: String ref` now takes the `else` branch. Inference also keeps a default type argument when the inferred type doesn't satisfy the constraint and each argument can be passed as the default: with `[A: String #read = String box]`, `f(consume i)` for a `String iso` now compiles with `A = String box`, where it used to be an error.

If you wrote a type argument whose capability is a subtype of a concrete constraint, write the constraint's capability instead. Where that isn't possible, because the type argument is a type parameter or the type sits inside another type such as `Array[A]`, or where you need the argument's own capability in the method, change the constraint to a capability set such as `#read`:

Before:

```pony
Holder[String ref](s)
```

After:

```pony
Holder[String box](s)
```
