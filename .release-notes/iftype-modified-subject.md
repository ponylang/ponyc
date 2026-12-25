## Fix unsound types in an `iftype` on `A!` or `A^`

A condition such as `iftype A! <: Foo tag` is about the alias of `A`. The alias of an `iso` is a `tag`, so the branch runs for a `Foo iso` as well as for a `Foo tag`. The compiler treated `A` as a `Foo tag` in the branch, so a program could copy an `iso`, or use a `ref` as an `iso`. In the same way, `iftype A! <: Foo box` runs for a `Foo trn`, and the compiler treated `A` as a `Foo box`. In the branch of `iftype A^ <: Foo iso^`, it treated `A` as a `Foo iso^`, which also let a program copy the `iso`. `iftype` method specializations had the same problems, and a type that inherited such a method could run the wrong specialization. This compiled, and stored a `Foo ref` in a holder of a `Foo iso`:

```pony
class Foo
  var n: U8 = 0

class Holder[A: Foo #any]
  var _f: (A | None) = None

  fun ref put(y: Foo ref) =>
    iftype A! <: Foo tag then
      let z: A = y
      _f = consume z
    end

  fun ref take(): (A^ | None) => _f = None
```

In the branch, `A` can now have each capability that lets the condition hold. `let z: A = y` is an error, because `A` can be a `Foo iso`. After `iftype A^ <: Foo iso^`, `A` is a `Foo iso`. If a branch needs the narrower type, use a condition on `A`. The branch then doesn't run for the other capabilities:

Before:

```pony
primitive P
  fun f[A: Foo #any](a: A): (A, A) ? =>
    iftype A! <: Foo #share then (a, a) else error end
```

After:

```pony
primitive P
  fun f[A: Foo #any](a: A): (A, A) ? =>
    iftype A <: Foo #share then (a, a) else error end
```

This also makes some safe code an error. If `A` can be a `Foo trn`, the branch of `iftype A! <: Foo box` now accepts the same code as the branch of `iftype A <: (Foo trn | Foo box)`. The compiler rejects some uses of a value with such a type: reading a field, a match capture such as `| let x: Foo box`, a partial application such as `a~method()`, and a `for` loop over `a.values()`. It can also no longer use the value as a `Foo box` after a condition that doesn't name `Foo`, such as `iftype A! <: SomeTrait box` with `[A: Foo #any]`. Use `iftype A! <: Foo box` or `iftype A! <: (Foo box & SomeTrait box)` there. For the other uses, assign the value to a variable with the type `Foo box` first, and use that:

Before:

```pony
primitive P
  fun f[A: Any #any](a: A): U8 =>
    var sum: U8 = 0
    iftype A! <: Array[U8] box then
      for v in a.values() do sum = sum + v end
    end
    sum
```

After:

```pony
primitive P
  fun f[A: Any #any](a: A): U8 =>
    var sum: U8 = 0
    iftype A! <: Array[U8] box then
      let array: Array[U8] box = a
      for v in array.values() do sum = sum + v end
    end
    sum
```

The right side can also be a type parameter, as in `iftype A! <: B`. If `B` can be a `tag` or a `box` and can also have another capability, such as `[A: Foo #any, B: Foo #any]`, the branch can run for a `Foo iso` as `A` and a `Foo tag` as `B`. The compiler no longer accepts an `A` as a `B` there. Use `iftype A <: B` if the branch needs that. The branch then runs only if `A` is a subtype of `B`.

A condition on `A!` that uses `A` as a type argument on its right side, such as `iftype A! <: Equatable[A] box`, is an error if `A` can have a capability in the branch that `Equatable` doesn't allow for its type argument. `Equatable` allows only `#read`, and here `A` could be a `trn`. Use `iftype A <: Equatable[A] #read`.
