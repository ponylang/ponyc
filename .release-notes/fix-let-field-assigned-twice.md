## Fix a `let` or `embed` field that a constructor could assign twice

A constructor could assign a `let` or `embed` field on some paths and then assign it again, so the field changed after it had a value:

```pony
class Foo
  let f: String
  new create(c: Bool) =>
    if c then f = "x" end
    f = "y"
```

The compiler now rejects this with `can't assign to a let or embed definition more than once`. One way to hit it is to assign the field in a `try` and assign a default after it. The assignment after the `try` also runs when the `try` succeeds, so it replaced the value assigned in the `try`:

```pony
class val Config
  new val create(env: Env) ? =>
    if env.args.size() < 2 then error end

  new val none() => None

actor Main
  let c: Config

  new create(env: Env) =>
    try
      c = Config(env)?
    end
    c = Config.none()
```

Assign the field once, from a `try` expression:

```pony
class val Config
  new val create(env: Env) ? =>
    if env.args.size() < 2 then error end

  new val none() => None

actor Main
  let c: Config

  new create(env: Env) =>
    c = try Config(env)? else Config.none() end
```

Putting the default in the `try`'s `else` clause also works, but only if nothing after the assignment in the `try` can raise an error.

As with reads of variables that may be undefined, the compiler follows every path through the constructor's control flow and doesn't use the values of conditions. So it also rejects a second assignment on a path that no run of the program takes:

```pony
class Foo
  let f: String
  new create(c: Bool) ? =>
    if c then f = "x" end
    if not c then f = "y" else error end
```
