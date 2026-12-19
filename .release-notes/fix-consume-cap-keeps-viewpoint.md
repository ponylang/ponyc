## Fix `consume <cap>` keeping the viewpoint of a viewpoint-adapted type

Consuming a value to a capability, as in `consume box x`, gave a type that still depended on a viewpoint when the type of `x` was viewpoint-adapted through a type parameter or `this`. For `x` of type `T->String ref`, `consume box x` had the type `T->String box`, not `String box`. The compiler then rejected the value where the exact type matters, such as a type argument:

```pony
class BoxedString
  var s: String ref = String
  fun box get(): this->String ref => s

primitive Example
  fun to_array[T: BoxedString #read](b: T): Array[String box] =>
    let x = b.get()
    let y = consume box x
    let arr = [y]
    arr
```

The compiler reported that `Array[T #read->String box]` has different type arguments than `Array[String box]`. This program now compiles: `consume box x` has the type `String box`.

The compiler still checks the requested capability against the capability the viewpoint gives the value, for every capability `T` or the receiver can have. `consume val x` and `consume ref x` remain errors in the example, because `x` can be a `String box`. One more consume now compiles: a value of type `val->T` can be consumed to `val` when `T` is a type parameter constrained to `ref`.

Three kinds of code that compiled before no longer compile. The first is code that relied on the old type. Before:

```pony
fun f[T: BoxedString #read](b: T): T->String box =>
  let x = b.get()
  consume box x
```

After:

```pony
fun f[T: BoxedString #read](b: T): String box =>
  let x = b.get()
  consume box x
```

`String box` isn't a `T->String box` when `T` is `val`.

The second is a `consume` to a capability that a view through an `iso` or a `trn` doesn't have. When a field's type is a type parameter constrained to `ref`, a read through an `iso` that is still in use is a `tag`, and a read through a `trn` is a `box`. Before, this compiled, and `consume ref x` had a type that still carried the viewpoint:

```pony
class Counter
class Cell[A: Counter ref]
  var item: A
  new create(a: A) => item = a

primitive Example
  fun f[A: Counter ref](c: Cell[A] iso) =>
    let x = c.item
    let y = consume ref x
```

`consume ref x` and `consume box x` through the `iso` are now errors, as is `consume ref x` through a `trn`. `consume tag x` through the `iso` and `consume box x` through the `trn` compile:

```pony
primitive Example
  fun f[A: Counter ref](c: Cell[A] iso): Counter tag =>
    let x = c.item
    consume tag x
```

The third is a `consume` on a parameter or a local `y` declared with a viewpoint type through `iso` or `trn`: `iso->A` or `trn->A` when `A` is constrained to `ref`, and `iso->A` when `A` is constrained to `trn`. The same type also describes a value read through an `iso` or a `trn` that is still in use, so `y` gets the capabilities of such a read. Before, `consume ref y` and `consume box y` compiled. Now `consume ref y` is an error, and `consume box y` and `consume val y` are errors through `iso`. `consume tag y` through `iso` and `consume box y` through `trn` compile.
