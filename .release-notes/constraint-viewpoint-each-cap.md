## Check type arguments against each capability of a viewpoint constraint

When a type parameter's constraint became a viewpoint, such as `L->String ref`, a type argument only had to meet one of the capabilities the viewpoint can give, and the program compiled. This program stores a `String ref` in `Holder2`, whose `B` is `String val` when `L` is `Foo val`, and reads it back as a `String val` while the `ref` alias still exists:

```pony
class Foo

class Holder2[B: String #read, A: B]
  var _b: (B | None) = None
  fun ref put(a: A) => _b = a
  fun ref take(): (B | None) => _b = None

primitive Mk[L: Any #read]
  fun make(): Holder2[L->String ref, String ref] =>
    Holder2[L->String ref, String ref]

actor Main
  new create(env: Env) =>
    let h = Mk[Foo val].make()
    let s: String ref = String .> append("hello")
    h.put(s)
    match h.take()
    | let v: String val => s.append(" mutated"); env.out.print(v)
    end
```

This printed `hello mutated`: a `String val` changed through a `ref` alias. `A`'s constraint `B` is `L->String ref`, which is `String ref`, `String val` or `String box` depending on `L`. A type argument must now meet such a constraint for every capability the viewpoint can give, so `String ref` is outside `A`'s constraint and the program doesn't compile. A type argument that is the same viewpoint meets it:

```pony
primitive Mk[L: Any #read]
  fun make(): Holder2[L->String ref, L->String ref] =>
    Holder2[L->String ref, L->String ref]
```

The same rule applies when a method's type parameter constraint becomes a viewpoint. For example, a class `C[B: String #read]` with `fun f[A: B](a: A)` is no longer a subtype of an interface whose `f` takes `A: String val` when `B` is `L->String ref`.

A type argument linked to the viewpoint only through its own constraint, as `M` in `class K[L: String #read, M: L]` with `Holder2[L->String ref, M]`, is now rejected too, though it meets the constraint for every `L`. [#7663](https://github.com/ponylang/ponyc/issues/7663) tracks accepting it again.
