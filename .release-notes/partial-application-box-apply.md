## Fix valid partial applications rejected when a method uses `this->`

When you bound an argument to a `this->` parameter such as `this->String ref` on a `ref` receiver, the partial application gave a lambda that needed a `ref` receiver. You couldn't use it where a `box` lambda is expected:

```pony
class C
  fun box m(x: this->String ref) => None

primitive P
  fun f(c: C, s: String ref) =>
    let g: {box (): None} ref = c~m(s)
    g()
```

```
right side must be a subtype of left side
    ref method is not a subtype of box method
```

This now compiles, as the lambda `{box ()(c, s): None => c.m(s)}` already did.
