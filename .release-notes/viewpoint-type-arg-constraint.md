## Require an exact capability from a viewpoint type argument

A type argument that is a viewpoint, such as `K->String trn`, could satisfy a concrete capability constraint such as `String box` even when, for some `K`, it is a `String trn`. That let a program instantiate a type parameter with a capability its constraint doesn't allow. This program aliased a `String trn` through a `Holder` whose constraint is `String box`, and changed a `String val`:

```pony
class Foo

class Holder[A: String box]
  var x: A
  var y: A
  new create(a: A) =>
    x = a
    y = a

primitive Mk[K: Any #read]
  fun make(s: K->String trn): Holder[K->String trn] =>
    Holder[K->String trn](consume s)

actor Main
  new create(env: Env) =>
    let s: String trn = recover trn String .> append("hello") end
    let h = Mk[Foo ref].make(consume s)
    let v: String val = (h.x = recover trn String end)
    h.y.append(" mutated")
    env.out.print(v)
```

This printed `hello mutated`. `ponyc` now requires every capability a viewpoint type argument can give to be in the constraint's capability: the exact capability for a concrete constraint, a member of the set for a capability set. So `Holder[K->String trn]` is a compile error, because with `K = Foo ref` it is a `Holder[String trn]`. The same applies to a `this->` type argument, because `this` can be `ref`, `val` or `box`, and to a capability set: `this->String iso` doesn't satisfy `#share`, because it is a `String iso` when `this` is `ref`.

When `ponyc` infers a type argument from an argument whose type is a viewpoint, such as a field read in a `fun box` method, it widens the type argument the same way it widens other inferred type arguments. `take_box(_s)` for a `_s: String ref` field and `fun take_box[A: String box](s: A)` infers `A = String box`, and `take(_s)` for an optional `_s: (String ref | None)` field and `[A: (String box | None)]` infers `A = (String box | None)`. A widened type argument is the one the call uses: with `fun id[A: String box](s: A): A`, `id(_s)` now returns a `String box`, not a `this->String ref`.

If you wrote a viewpoint type argument, write a type with the constraint's capability instead, or change the constraint to a capability set that holds every capability the viewpoint can give. For example, `this->String ref` can be `String ref`, `String val` or `String box`, and `#read` holds all three.

Before:

```pony
class Holder[A: String box]

class C
  let _s: String ref = String
  fun box holder(): Holder[this->String ref] => Holder[this->String ref]
```

After:

```pony
class Holder[A: String box]

class C
  let _s: String ref = String
  fun box holder(): Holder[String box] => Holder[String box]
```
