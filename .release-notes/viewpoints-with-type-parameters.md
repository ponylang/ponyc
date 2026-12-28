## Fix valid programs being rejected when a viewpoint depends on a type parameter

`ponyc` rejected some valid programs in which the type of a value depends on `this` or on a type parameter. That happened if no single type fits every capability that `this` or the type parameter can have. It also happened if the program isn't valid for a capability that the constraint or an `iftype` rules out.

For example, `ponyc` rejected both methods below with "function body isn't the result type":

```pony
class Counter
  var n: U32 = 0

class Box[T: Counter #any]
  var _item: T
  new create(item: T) => _item = consume item

  fun other_item(other: Box[T] iso): this->T =>
    (consume other)._item

primitive P
  fun take[A: (Counter trn | Counter ref)](c: iso->A): A =>
    consume c
```

Both methods compile now. The same goes for a `match`, an `as`, a type argument, a field of such a value and a local without a written type.

Some programs that compiled before are errors now.

`ponyc` now finds more matches to be exhaustive. An `else` or a later case in such a `match` is an error, because it can never run. An `as` that always succeeds is an error for the same reason. For example, this compiled before:

```pony
class Counter
  var n: U32 = 0

primitive P
  fun view(c: Counter val): String =>
    match c
    | let v: this->Counter ref => "counter"
    else
      "something else"
    end
```

The `this` of a primitive is never a `ref`, so `this->Counter ref` is a `val` or a `box`, and a `Counter val` is always one of these. To fix the error, remove the `else`:

```pony
  fun view(c: Counter val): String =>
    match c
    | let v: this->Counter ref => "counter"
    end
```

Some captures that could break a capability are errors now. Before, `ponyc` accepted the method below:

```pony
primitive P
  fun take[A: (Counter iso | Counter val), B: (A | None)](c: box->A!) =>
    match c
    | let b: B! => None
    end
```

If `B` is a `Counter val` and `c` is a `Counter tag`, the `match` could take the `tag` as a `val`. To fix the error, capture a type that is safe for each type argument:

```pony
primitive P
  fun take[A: (Counter iso | Counter val), B: (A | None)](c: box->A!) =>
    match c
    | let b: Counter tag => None
    end
```

This also rejects a few captures that are safe. In the example below, `A` can only be a `Counter val` inside the `iftype`, but `ponyc` still checks `B` against the `Counter tag` in the constraint:

```pony
primitive P
  fun take[A: (Counter tag | Counter val), B: (A | None)](c: ref->A) =>
    iftype A <: Any #read then
      match c
      | let b: B => None
      end
    end
```

To make it compile, write `iftype A <: Counter val`.

In a branch that no type argument reaches, such as `iftype A <: Counter iso^` for an `A: Counter #any`, a value with a type such as `T->A` now has the type that it has for a `Counter iso^`. Code there that assigns such a value without a `consume` can be an error. The branch never runs, so you can remove it.
