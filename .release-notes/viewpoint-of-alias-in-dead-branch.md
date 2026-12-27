## Fix valid type aliases behind a viewpoint rejected in an `iftype` branch that never runs

No type argument for `[A: C box]` is a `C tag`, so the branch in this program never runs. `ponyc` doesn't check a type argument against its constraint in such a branch, but it still did that for a type alias behind a viewpoint, and reported "type argument is outside its constraint":

```pony
class C

class Holder[A: C val]

type HolderOf[A: C val] is Holder[A]

class Box[A: C box]
  fun f() =>
    iftype A <: C tag then
      let x: (this->HolderOf[A] | None) = None
    end

actor Main
  new create(env: Env) => None
```

The program compiles now, as it already did with `HolderOf[A]` and with `this->Holder[A]`. The same goes for a method with an `iftype` guard that no type argument satisfies.
