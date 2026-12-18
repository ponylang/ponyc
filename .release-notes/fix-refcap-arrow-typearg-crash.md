## Fix compiler crash on a match with refcap viewpoints in type arguments

The compiler could crash with ``is_x_sub_x_impl: Assertion `0` failed`` when it checked a `match` or `as` that compared generic types whose type arguments used the same refcap viewpoint over different types, such as `Wrap[box->A]` and `Wrap[box->B]`. The same crash could happen when a match compared a class with an interface such as `Equatable[B]`, if the class's own methods also used such a viewpoint, such as `fun eq(that: box->A)`. For example, the compiler crashed on this program:

```pony
class Wrap[X]

class Holder
  fun f[A: Any val, B: Any val](x: (Wrap[box->A] | None)) =>
    match x
    | let y: Wrap[box->B] => None
    end
```

The compiler no longer crashes on these expressions.
