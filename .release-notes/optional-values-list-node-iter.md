## Change how `ListNode` and `Iter` take an optional value

`ListNode` from `collections` and `Iter` from `itertools` could handle an item as if it were missing. This happened for some item types that are a trait or an interface and aren't a `val`, such as `Stringable ref`, `Any box` or `Any tag`. A `ListNode[Stringable ref]` raised an error for an item that it had. Reading an item of a `List[Any ref]` through a `ref` always failed. An `Iter[Any ref]` could lose items, never end, or crash. These types work now, but some signatures had to change.

**`ListNode`**

`create` and `update` take an `A`, where it was an `(A | None)`. Use `ListNode.empty` to create a node without an item, and `pop` to remove the item of a node.

Before:

```pony
let node = ListNode[String]
try node.update("a")? end
try node.update(None)? end
```

After:

```pony
let node = ListNode[String].empty()
try node.update("a")? end
try node.pop()? end
```

If the type of the item includes `None`, such as `(String | None)` or `Any val`, a node with `None` as its item isn't an empty node now. `apply`, `update` and `pop` return that `None`, and raise an error only if the node has no item. Before, they returned `None` for a node without an item.

**`Iter.filter_map` and `Iter.filter_map_stateful`**

To skip an element, raise an error in your function. Before, you returned `None`. If the type of the result includes `None`, a returned `None` is an item, as before.

Before:

```pony
Iter[I64](numbers.values())
  .filter_map[USize](
    {(i: I64): (USize | None) => if i >= 0 then i.usize() end })
```

After:

```pony
Iter[I64](numbers.values())
  .filter_map[USize](
    {(i: I64): USize ? => if i >= 0 then i.usize() else error end })
```

**`Iter.maybe`**

The value that you give to `maybe` now has to be a `val` or a `tag`, and its capability has to match the type of the items. `maybe` has a new type parameter for the type of the value, which is the type of the items by default. You can't use `maybe` with an `Iter[Stringable]`, whatever the value is, because `Stringable` without a capability is a `box`. If generic code calls `maybe`, constrain the type parameter to `#share`. For other types, use the two new constructors. `Iter.once` creates an iterator with one item, and `Iter.empty` creates an iterator without items.

Before:

```pony
fun items(x: (Array[U8] | None)): Iter[Array[U8]] =>
  Iter[Array[U8]].maybe(x)
```

After:

```pony
fun items(x: (Array[U8] | None)): Iter[Array[U8]] =>
  match x
  | let a: Array[U8] => Iter[Array[U8]].once(a)
  | None => Iter[Array[U8]].empty()
  end
```

`Iter.once` takes an `iso` or a `trn` too, for an `Iter[String iso^]` or an `Iter[String trn^]`.
