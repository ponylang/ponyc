## Fix compiler crash on a method chain on a literal number

The compiler crashed with an assertion failure, instead of reporting an error in your code, when a method chain (`.>`) called a method such as `add` or `neg` on a literal number:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = 1.>add(1)
```

The compiler now reports "can't do method chaining on a literal number" at the chain, the same way it reports "can't do partial application on a literal number" for `1~add(1)`. A chain on a typed number, such as `U8(1).>add(1)`, still compiles.
