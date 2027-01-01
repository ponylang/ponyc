## Report an error if `ponyc` can't tell whether an `iso` or a `trn` can use a method

An `iso` can use a `ref` or a `box` method, and a `trn` can use a `ref` method, if the arguments are safe to store in it and the result is safe to take out of it. For some types `ponyc` can't tell, because the check would never end. That's the case for an interface with a method whose result is a larger version of the interface. In this program, `ponyc` can't tell whether an `Item` is a `Nested[None]`:

```pony
interface tag Nested[T: Any #any]
  fun tag go(y: U8): Nested[Nested[T]]

class Item
  fun tag go(y: U8): Item tag => this

trait Keeps
  fun ref put(x: Any tag): None
trait Ignores
  fun tag put(x: Any tag): None
  fun ignores(): None

primitive Put
  fun apply(r: (Ignores iso & Keeps iso), x: (Nested[None] tag | Item ref)) =>
    r.put(x)
```

If it is one, `x` is always a `tag`, and `r` can use the `put` of `Keeps`. If it isn't, `x` can be an `Item ref`, and `r` can only use the `put` of `Ignores`. `ponyc` ignored the `put` of `Keeps` and compiled this with the types of `Ignores`. Now it's an error. The same goes for `addressof`, and for a partial application if `ponyc` can't tell about its result or about an argument that you give it. It's also an error if the receiver isn't sendable and is from outside a `recover` expression, and `ponyc` can't tell whether an argument or the result is sendable. All of this is about a receiver whose type is an intersection, such as `(Ignores iso & Keeps iso)`, a union with such an intersection in it, or a type parameter whose constraint is an intersection. With a receiver of a single type, such a call was already an error.

To fix a call, you can `consume` the receiver. That doesn't help for a partial application or for `addressof`. In a `recover` expression, a consumed receiver from outside that isn't sendable is a `tag`, so it can only use a `tag` method. Unless the receiver's type is a union, you can also give the receiver the type of the member with the method that you want. Use a capability that the method accepts, such as `tag` here:

```pony
  fun apply(r: (Ignores iso & Keeps iso), x: (Nested[None] tag | Item ref)) =>
    let i: Ignores tag = r
    i.put(x)
```

The type of a `.>` chain on an `iso` or a `trn` depends on the same check. If the arguments are safe to store in the receiver, the chain keeps the receiver's capability. If they aren't, it can get a weaker one:

```pony
class Store
  fun ref put(x: Any tag) => None

primitive Fill
  fun apply(s: Store iso, x: (Nested[None] tag | Item ref)): Store ref =>
    (consume s).>put(x)
```

If `ponyc` couldn't tell, it used the weaker type, here `Store ref` instead of `Store iso^`. Now that's an error that shows both types, even if you don't use the value of the chain. To fix it, give the receiver the weaker type first:

```pony
  fun apply(s: Store iso, x: (Nested[None] tag | Item ref)): Store ref =>
    let s': Store ref = consume s
    s'.>put(x)
```
