## Reject `iso` and `trn` values in `with` blocks

A `with` block calls `dispose()` on its variables, no matter how you leave the block, so they can't be `iso` or `trn`. `ponyc` didn't check that. It gave you a `tag` in place of an `iso` and a `box` in place of a `trn`. Now it's an error.

A class without a constructor gets one that is `iso`, so this compiled before and is an error now:

```pony
class Resource
  fun dispose() => None

actor Main
  new create(env: Env) =>
    with r = Resource do
      None
    end
```

If the class is yours, give it a constructor that isn't `iso` or `trn`:

```pony
class Resource
  new create() => None
  fun dispose() => None
```

If it isn't, turn the value into a `ref` or a `val` before the `with`:

```pony
actor Main
  new create(env: Env) =>
    let resource: Resource ref = Resource
    with r = resource do
      None
    end
```

The same goes for a type parameter that can be `iso` or `trn`.

If the value of an assignment or the initialiser of a `with` has an error, `ponyc` no longer adds "cannot infer type of" errors for the new variables on its left side.
