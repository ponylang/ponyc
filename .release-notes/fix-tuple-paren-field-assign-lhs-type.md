## Check tuple and parenthesized field assignments against declared field types

Previously, when a program assigned to a field inside a tuple destructuring (such as `(i.f, _) = (tg, "")`) or parentheses (such as `(i.f) = tg`), the compiler checked the right-hand side against the viewpoint-adapted field type instead of the field's declared type. For an `iso` receiver with a `box` field, viewpoint adaptation widened `box` to `tag`, so the compiler allowed writing a `tag` value into a `box` field and later reading it through a `box` reference after converting the receiver to `ref`.

The compiler now checks tuple and parenthesized field assignments against the field's declared type, matching direct field assignment (`i.f = tg`). As a result, the compiler also rejects parenthesized field assignments where a `new ref` constructor call previously auto-recovered through the viewpoint-adapted type of a `box`, `ref`, or `trn` field on an `iso` or `trn` receiver (such as `(i.fr) = Item`), matching direct field assignment.

Before:

```pony
class Boxed
  var f: String box = ""

actor Main
  fun bad(i: Boxed iso, tg: String tag): USize =>
    // Previously compiled even though i.f is String box; now rejected:
    (i.f, _) = (tg, "")
    let r: Boxed ref = consume i
    r.f.size()

  new create(env: Env) =>
    None
```

After:

```pony
class Boxed
  var f: String box = ""

actor Main
  fun ok(i: Boxed iso, v: String val): USize =>
    // Assign a sendable subtype of String box (such as String val):
    (i.f, _) = (v, "")
    let r: Boxed ref = consume i
    r.f.size()

  new create(env: Env) =>
    None
```

For parenthesized field assignments with a `new ref` constructor call on `iso` or `trn` receivers, recover the constructor explicitly:

Before:

```pony
class Item
  new ref create() => None

class Boxed
  var fr: Item ref = Item

actor Main
  fun bad(i: Boxed iso) =>
    // Previously compiled via viewpoint adaptation; now rejected like i.fr = Item:
    (i.fr) = Item

  new create(env: Env) =>
    None
```

After:

```pony
class Item
  new ref create() => None

class Boxed
  var fr: Item ref = Item

actor Main
  fun ok(i: Boxed iso) =>
    (i.fr) = recover iso Item end

  new create(env: Env) =>
    None
```
