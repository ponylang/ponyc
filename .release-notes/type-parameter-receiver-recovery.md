## Fix false errors for calls on type parameters that can be `iso` or `trn`

`ponyc` can treat an `iso` or `trn` receiver as a `ref` for a call, if the arguments are safe to move into it and the result is safe to move out of it, for example because they're sendable. It didn't do that for a type parameter that can have more than one capability. So this was an error, though both a `C trn` and a `C ref` can call `inc`:

```pony
class C
  var n: U32 = 0
  fun ref inc() => n = n + 1

primitive P[A: (C trn | C ref)]
  fun f(x: A) => x.inc()
```

It now compiles. So does a call to a `fun box` method on a type parameter with a constraint like `(C iso | C val)`. You can also pass a value whose type is such a type parameter to a `fun ref` method of a `trn`, or assign it to a field of a `trn`, if that's safe for each capability that the value can have.
