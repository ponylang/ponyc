## Fix `recover` rejecting valid programs when the type is a viewpoint

`ponyc` rejected `bad` with "can't recover to this capability", but it accepted `good`:

```pony
class Box[A]
  var f: (A | None) = None

primitive P
  fun good[A: String iso](b: Box[A] val): (String val | None) =>
    recover b.f end

  fun bad[A: String iso](b: Box[A] val): (String val | None) =>
    recover val b.f end
```

If you read a `String iso` field through a `val`, you get a `String val`, so `recover val` is valid. Both methods compile now. `recover box` had the same problem. `recover iso` rejected some viewpoints too, such as a `trn->A` with `A: (Dog trn | Cat ref)`, and a `recover` without a capability didn't change that one to an `iso`.

For some viewpoints, the result also had a different capability from the one that you wrote. For example, `recover ref` for a `trn->A` with `A: String ref` gave you a `trn`. Now the result has the capability that you write.

Some programs that compiled before are errors now, because they need the old result. For example, `recover box` could give you a `val`, so this compiled:

```pony
class Cell[A]
  let f: A
  new create(a: A) => f = consume a

primitive P
  fun read[A: String ref](c: Cell[A] val): String val =>
    recover box c.f end
```

To fix the error, write the capability that you need:

```pony
  fun read[A: String ref](c: Cell[A] val): String val =>
    recover val c.f end
```

In the same way, write `recover trn` if you need the `trn` that `recover ref` gave you for a `trn->A`. For a `this->A`, the result of `recover box` is an `A box` now, and not a `this->A box`. Change the type that you wrote to `A box`, or use `recover val`.
