## Fix false "identity comparison with a new object" error on `Pointer` and `NullablePointer` constructors

The compiler rejected `is` and `isnt` when one side was a `Pointer` or `NullablePointer` constructor call, with the error "identity comparison with a new object will always be false". Identity on those types compares addresses, and their constructors don't create an object, so the comparison can be true. The compiler now accepts it:

```pony
actor Main
  new create(env: Env) =>
    let p = Pointer[U8]
    env.out.print((p is Pointer[U8]).string())
```

This program prints `true`.
