## Infer the capability of a lambda from a viewpoint-adapted type

If you leave out the capability of a lambda, the compiler takes it from the type that the context expects. If that type depended on the receiver, as `this->({(U64): U64} ref)` does, the compiler used `ref`, which doesn't fit for every receiver:

```pony
class Counter
  fun next(): this->({(U64): U64} ref) =>
    {(x) => x + 1}
```

This was an error, although each caller can use a new lambda here. The lambda now gets the most general capability that fits. The same goes for a type parameter in place of `this`, as in `A->({(U64): U64} ref)`, and for a partial application such as `this~add()`.
