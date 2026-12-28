## Apply a capability on a type alias to the elements of the tuples in it

A capability on a type alias, such as `Entry val`, applies to each type in the alias. `ponyc` didn't apply it to the elements of a tuple in a union. Now it does, so `Entry val` means the same as if you write `val` on each type and each element.

```pony
type Entry is (None | (String ref, U8))

primitive P
  // Before: Entry val was (None | (String ref, U8)).
  // Now: Entry val is (None | (String val, U8)).
  fun f(x: Entry val): (None | (String val, U8)) => x
```

The capability also applies to numbers in the tuple. The number in an `Entry ref` is a `U8 ref`, and a literal is a `U8 val`, so `(String, 5)` isn't an `Entry ref` anymore. The same goes for `iso` and `trn`. If you want the elements to keep their capabilities, write the capability in the definition and leave it out where you use the alias:

```pony
// Before, used as `Data val`
type Data is (Array[U8] | (String ref, U8))

// After, used as `Data`
type Data is (Array[U8] val | (String ref, U8))
```

A capability that an element can't have is now an error too. An example is `iso` on an alias that has a bare lambda type in a tuple. Another one is `box` on an alias that puts your own type parameter in a tuple, if that type parameter has no constraint. In that case, give it the constraint `Any #any`:

```pony
type Item[A] is (None | (A, U8))

// Before
fun f[B](x: Item[B] box) => None

// After
fun f[B: Any #any](x: Item[B] box) => None
```
