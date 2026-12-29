## Fix automatic constructor recovery for intersections, unions, and viewpoints

`ponyc` previously failed to automatically recover constructor calls for three kinds of target types. It did not recover an intersection that reduces to one named type, such as `(SubI val & SuperI val)`. It also did not recover a union whose members reduce to one named type after narrowed viewpoints simplify, such as `(T->Foo ref | Foo val)` inside `iftype T <: Boxed val`, or a viewpoint whose right side is a union or intersection, such as `T->(Foo ref | Foo val)`.

`ponyc` now automatically recovers constructor calls for those target types whenever they reduce to a single named type with a concrete capability:

```pony
trait SuperI
trait SubI is SuperI
class Foo is SubI
  new ref create() => None

class Boxed

primitive P
  fun isect(): (SubI val & SuperI val) => Foo

  fun narrowed_union[T: Boxed #read](fallback: (T->Foo ref | Foo val)):
    (T->Foo ref | Foo val)
  =>
    iftype T <: Boxed val then Foo else fallback end

  fun compound_arrow[T: Boxed val](): T->(Foo ref | Foo val) => Foo
```
