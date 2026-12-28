## Accept overrides and interface matches that fit an intersection constraint as a whole

A type argument for the constraint `(T #any & Any #share)` is a `T` that's `val` or `tag`. The constraint `T #share` accepts the same type arguments, but `ponyc` rejected an override with `T #share` if the overridden method had the intersection. So this program was an error:

```pony
trait T

trait Base
  fun f[A: (T #any & Any #share)](): None

class Foo is Base
  fun f[A: T #share](): None => None
```

It now compiles. It also compiles if `Base` is an interface, and you use a `Foo` as a `Base` without `is Base`.

`ponyc` rejected some type parameters as type arguments for the same reason. With `[A: ((T #any & Any #share) | U ref)]`, you can now pass `A` where the constraint is `(T #share | U ref)`. You can also leave out a lambda's parameter types for an intersection of two interfaces if their constraints accept the same type arguments, such as `(T #any & Any #share)` and `T #share`. Before, you had to write them.

Two interfaces are now equivalent if they differ only in constraints that accept the same type arguments. With an interface `I1` that has the method `f[A: (T #any & Any #share)]()` and an interface `I2` that has `f[A: T #share]()` instead, an `Array[I1]` is an `Array[I2]`.

`match`, `as` and `iftype` use the same rule. If `Base` is an interface, a `Foo` without `is Base` now matches it. So the case or the branch for `Base` can run where a later one, or the `else`, ran before:

```pony
primitive Show
  fun apply(x: Any box): String =>
    match x
    | let b: Base box => "Base"
    | let f: Foo box => "Foo"
    else
      "something else"
    end
```

For such a `Foo`, this gave `Foo`. It now gives `Base`. To get `Foo` again, put the case for `Foo` first:

```pony
primitive Show
  fun apply(x: Any box): String =>
    match x
    | let f: Foo box => "Foo"
    | let b: Base box => "Base"
    else
      "something else"
    end
```

`ponyc` reports an error for only some of the programs that this changes. It's an error if the earlier cases of a `match` cover every type that the value can have, and there is still a case or an `else` after them. It's also an error if an earlier specialization matches all the types that a later one matches, and if you use `as` for a type that the value always has. Remove the code that can't run, or the `as`. Other cases, and the branches of an `iftype`, change without an error.

If no type argument fits a constraint, such as `(T val & Any ref)`, nothing can call the method. An override of it can now have almost any constraint. The exception is one that names a single class or primitive, such as `U8`.

Sometimes that depends on itself. In this program, a `Text` only is a `Compared` if no type argument fits `(Text ref & Compared ref)`, and that depends on whether a `Text` is a `Compared`:

```pony
interface Compared
  fun max[A: (Text ref & Compared ref)](): None

class Text
  fun max[A: Stringable ref](): None => None

actor Main
  new create(env: Env) =>
    let x: Any ref = Text
    match x
    | let c: Compared => env.out.print("Compared")
    end
```

`ponyc` took that as a "no" before. It's now an error, because `ponyc` can't decide it. To fix it, remove the interface from its own constraint, or give the class a constraint that allows one of the two types, such as `[A: Text ref]`.
