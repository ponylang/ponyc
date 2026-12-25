## Report an error in a shared `match` case body only once

When several patterns share the body of a `match` case, ponyc reported a mistake in that body once for each pattern:

```pony
actor Main
  new create(env: Env) =>
    match env.args.size()
    | 1 | 2 | 3 =>
      let s: String = U8(1)
      env.out.print(s)
    end
```

That gave you the same "right side must be a subtype of left side" three times. Now you get it once. A line under an error, such as "an error can be raised here", isn't repeated for each pattern anymore either.

ponyc also reported some mistakes in the names of a `with` block two times, such as `with x = a, x = b do`, which uses the name `x` again. Now you get those once too.

If the patterns capture a variable, as in `| let a: U8 | let a: String =>`, you can still get an error for each pattern, because the variable can have a different type in each.
