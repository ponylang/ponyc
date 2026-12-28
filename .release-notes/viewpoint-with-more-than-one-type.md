## Fix valid programs being rejected when a viewpoint can be more than one type

The type that a viewpoint such as `K->Counter ref` gives depends on `K`. It's a `Counter ref` if `K` is a `ref`, a `Counter val` if `K` is a `val` and a `Counter box` if `K` is a `box`. `ponyc` rejected some valid programs because no single member of a union accepted all of these types, although each type had a member that accepted it.

It also rejected some programs where a type parameter at the right of the `->` has a constraint. In `same` below, `H` is a `Holder[K] ref`, so a `K->H` is always a `K->Holder[K]`.

Both methods below failed with "function body isn't the result type", and compile now:

```pony
class Counter
  var n: U32 = 0

class Holder[K: Counter #read]
  let counter: Counter = Counter

primitive P
  fun find[K: Counter #read](c: K->Counter ref):
    (Counter ref | Counter val | None)
  =>
    iftype K <: (Counter ref | Counter val) then c end

  fun same[K: Counter #read, H: Holder[K] ref](h: K->H): K->Holder[K] =>
    h
```

The same fix applies to an assignment, a `match` and a type argument.

In a primitive, `this` is only a `val` or a `box`. So with `class Shared[A: Counter #share]`, a `fun box` method of a primitive can now use a `Shared[this->Counter iso]`.
