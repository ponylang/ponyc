## Fix viewpoint-adapted types keeping named receiver types on the left side

When a field read or method call adapted a type parameter through a named receiver type (a `class`, `actor`, `primitive`, `struct`, `trait`, or `interface`) such as `Cell[T, U] box`, `ponyc` kept that receiver type on the left side of the arrow (`Cell[T, U] box->U`) instead of reducing it to its capability (`box->U`). Passing the adapted value to a generic constructor inside an `iftype` branch that narrows `T` caused `ponyc` to infer a type argument containing `Cell[T, U]`. Capturing the constructed value in a lambda or returning it from the `iftype` then failed because `T` does not satisfy `Cell`'s constraint outside the branch.

`ponyc` now reduces readable named receiver types (other than `iso^` and `trn^`) to their capability: `box`, `box^`, `box!`, and `trn!` become `box` (`box->U`); `val`, `val^`, and `val!` become `val` (`val->U`); `iso` becomes `iso` (`iso->U`); and `trn` becomes `trn` (`trn->U`). `ponyc` also drops `ref` receivers (including `ref^` and `ref!`) and `ref->` viewpoints, leaving `U`. Wrapping a viewpoint-adapted field or method result in a generic inside an `iftype` branch now compiles without manual type arguments:

```pony
trait Named

class Cell[T: Named #read, U: Any #send]
  var item: U

  new create(u: U) => item = consume u

class Wrap[X: Any #any]
  let v: X

  new create(v': X) => v = consume v'

primitive Example
  fun apply[T: Any #any, U: Any #send](u: U): (Wrap[box->U] | None) =>
    iftype T <: Named #read then
      let cell: Cell[T, U] box = Cell[T, U](consume u)
      let wrapped = Wrap(cell.item)
      let capture = {()(wrapped) => None }
      wrapped
    else
      None
    end
```

`ponyc` also prints the shorter capability form (`box->U` instead of `Cell[T, U] box->U`) in error messages for viewpoint-adapted types. For an ephemeral `iso^` or `trn^` receiver, `ponyc` still keeps the receiver type on the left side unless the viewpoint reduces to `val->`.
