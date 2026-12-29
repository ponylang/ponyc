## Check each branch of an `iftype` in a write to a field of an `iso` or `trn`

When you write to a field of an `iso` or a `trn`, either the value or the type of the field has to be safe for that object. For example, you can write a `Foo ref` to a `Foo tag` field of an `iso`, but not to a `(Foo tag | String ref)` field. If the value is an `iftype`, `ponyc` now checks each branch on its own, with what the condition says about the type parameter. Some safe writes that were errors now compile:

```pony
class Foo

class Holder[A: Any #any]
  var item: (A | None) = None

primitive P
  fun f[A: Any #any](h: Holder[A] iso, r: Foo ref) =>
    h.item = iftype A <: Foo tag then r else None end
```

If `A` is a `Foo tag`, the field can only hold a `Foo tag` or `None`, so it's safe to write a `Foo ref` to it.

Before, the branches could also count together. A `Foo ref` in one branch and a `Foo tag` in another one made a `Foo tag`. This program compiled, and it's an error now:

```pony
class Foo

class Holder
  var item: (Foo tag | String ref) = Foo

primitive P
  fun f[A](h: Holder iso, r: Foo ref, t: Foo tag) =>
    h.item = iftype A <: U8 then r else t end
```

Give the `iftype` a type first:

```pony
class Foo

class Holder
  var item: (Foo tag | String ref) = Foo

primitive P
  fun f[A](h: Holder iso, r: Foo ref, t: Foo tag) =>
    let item: Foo tag = iftype A <: U8 then r else t end
    h.item = item
```

The same goes for a tuple of fields, such as `(h.item, h.other) = iftype ... end`.
