## Give an error when `ponyc` can't decide whether to remove a `this->`

`ponyc` removes the `this->` from a type such as `this->T` where it makes no difference, for example where an `iftype` makes `T` a `val`. First it checks that the constraints on `T` can be met there. With generic types that use themselves with larger and larger type arguments, that check can stop without an answer. Before, `ponyc` then kept the `this->` without an error. Now you get an error where the program uses the type. This can also happen without an `iftype`, if the constraint in the declaration of `T` is an intersection of such types.

This program compiled before, and doesn't now:

```pony
interface val Source[A]
  fun next(): Source[Array[A]]

interface val Stream[A]
  fun next(): Stream[Array[A]]

class Box[A]
  let value: A
  new create(value': A) => value = consume value'

class Holder[T: Box[Stream[U8]] #read]
  let _item: T
  new create(item: T) => _item = item

  fun show(): String =>
    iftype T <: Box[Source[U8]] val then
      let i = _item
      "val"
    else
      "other"
    end
```

The error is at the `_item` in `show`: "can't determine whether 'this->' can be removed from the type this->T val". A `T` is a `Box[Stream[U8]]`, and `ponyc` can't tell whether that can also be a `Box[Source[U8]]`. To fix it, use the same type in the condition as in the constraint:

```pony
  fun show(): String =>
    iftype T <: Box[Stream[U8]] val then
      let i = _item
      "val"
    else
      "other"
    end
```

If you need the `Box[Source[U8]] val` condition, read the field before the `iftype`, into a variable with a type that doesn't use `T`:

```pony
  fun show(): String =>
    let i: Box[Stream[U8]] box = _item
    iftype T <: Box[Source[U8]] val then
      "val"
    else
      "other"
    end
```
