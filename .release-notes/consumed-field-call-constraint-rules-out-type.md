## Fix a crash on a call after a field's `consume` when a constraint rules out a type

After you consume a field, and until you assign it again, you can't call a method that could use the field. If the object's type is a type parameter, `ponyc` checks the types in its constraint. It also counted types that the object can't have at that point, so it rejected some valid programs and crashed on others. This program crashed it:

```pony
trait Named
  fun name(h: Holder)

class val Safe is Named
  fun name(h: Holder) => None

class Bad is Named
  fun name(h: Holder) => h.data = recover Data end

class Data

class Holder
  var data: Data iso = recover Data end

  fun ref run[A: (Bad ref | Safe val)](a: A) =>
    data = (send(consume data); iftype A <: Named #share then a.name(this) end; recover Data end)

  fun send(d: Data iso) => None

actor Main
  new create(env: Env) =>
    Holder.run[Safe](Safe)
    env.out.print("ok")
```

`Bad.name` uses `data`. But in the `iftype`, `A` has to be a `Named #share`, and a `Bad ref` isn't one. So `A` is a `Safe val`, and `Safe.name` doesn't use `data`. Now the program compiles.

`ponyc` still rejects some valid calls. If there are too many combinations of types, it stops before it has checked them all. If the constraint has a `B!` in it, or the `iftype` condition has a `B!` or a `B^` in it, where `B` is another type parameter, `ponyc` doesn't use the types in `B`'s constraint to rule out other types. For example, it rejects `a.name(this)` with `[B: (Bad val | Safe val), A: ((Bad ref | Safe val) & B!)]`.
