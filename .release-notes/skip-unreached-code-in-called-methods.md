## Fix false errors for generic methods called while a field is consumed

When you consume a field and then call a method before you assign the field again, ponyc checks that the method doesn't use the field. In a generic method, or a method of a generic class, an `iftype` can end the method early for some type arguments. A call with those type arguments was an error even if the method could never get to the code that uses the field:

```pony
class Item

class Holder
  var _item: Item ref = Item

  fun ref _touch() =>
    let i = _item

  fun ref update[A]() ? =>
    iftype A <: U8 then error end
    _touch()

  fun ref replace() =>
    // This was an error, although update[U8] never calls _touch.
    _item = (consume _item; try update[U8]()? end; Item)
```

This program now compiles. The same is true when the `iftype` ends with `return`, `break` or `continue`, and when it's part of a larger expression: if an argument of a call always raises an error, the method is never called, so it can use the field. A call that can use the field is still an error. In the example above, `update[String]()` is rejected.
