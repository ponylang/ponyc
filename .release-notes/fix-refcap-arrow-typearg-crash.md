## Fix compiler crash on a match with refcap viewpoints in type arguments

The compiler could crash with ``is_x_sub_x_impl: Assertion `0` failed`` when it checked a `match` or `as` whose operand and pattern both had a type argument with the same refcap viewpoint, such as `Wrap[ref->T]`. For example, the compiler crashed on this program:

```pony
class Inner
class Wrap[X]
type Eph[X] is X^

class Holder
  fun box f[T: Inner #send](
    x: Wrap[Eph[ref->T]] iso, v: Wrap[ref->T] iso, b: Bool)
  =>
    match (if b then consume x else consume v end)
    | let y: this->Wrap[ref->T] iso => None
    end
```

The compiler now checks these matches without crashing.
