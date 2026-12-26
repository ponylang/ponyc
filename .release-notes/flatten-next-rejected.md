## Fix `Promise.flatten_next` never resolving after its reject function returns a promise

The promise that `flatten_next` returns was never fulfilled or rejected if the original promise was rejected and the function that you gave for `rejected` returned a promise. So this program printed nothing:

```pony
use "promises"

actor Main
  new create(env: Env) =>
    let p = Promise[None]
    p.flatten_next[String](
      {(x: None) => Promise[String]},
      {() => Promise[String] .> apply("recovered")})
      .next[None]({(s: String) => env.out.print("got " + s)})
    p.reject()
```

It prints `got recovered` now. If the returned promise is rejected, the next one is rejected too.
