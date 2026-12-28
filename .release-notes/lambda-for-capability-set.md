## Fix lambdas being rejected for type parameters with a capability set

You couldn't pass a lambda for a type parameter whose constraint has a capability set such as `#read`, unless you wrote the lambda's capability:

```pony
interface Callback
  fun apply(a: U8)

primitive P
  fun run[C: Callback #read](c: C) => c(1)

actor Main
  new create(env: Env) =>
    // This was an error
    P.run({(a: U8) => None})
```

It compiles now. The lambda gets the capability that it has without an expected type: `val`, or `ref` if it captures something. The same goes for a partial application such as `P.run(foo~bar())`.
