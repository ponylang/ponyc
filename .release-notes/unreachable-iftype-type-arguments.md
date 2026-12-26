## Fix valid type arguments rejected in an `iftype` branch that never runs

An `iftype` compares capabilities exactly, so no type argument for `[A: C box]` is a `C tag`, and the branch in this program never runs. `ponyc` still checked `A` against the constraint of `Holder` there, and reported "type argument is outside its constraint":

```pony
class C

class Holder[A: C val]

primitive P
  fun f[A: C box]() =>
    iftype A <: C tag then
      let x: (Holder[A] | None) = None
    end

actor Main
  new create(env: Env) =>
    P.f[C box]()
```

The program compiles now. The same goes for a method call or a constructor call with such a type argument, for nested `iftype`s whose conditions can't both hold, and for a method with an `iftype` guard that no type argument satisfies. In a lambda, an object literal or a partial application, `ponyc` still checks these type arguments.
