## Reject `consume this` in constructors

A constructor returns the new object, so consuming `this` there doesn't give you anything: `this` is never `iso` or `trn` in a constructor, and you can use it without the `consume`. `ponyc` accepted it if nothing after it used `this`, but gave you an error for a `return` after it. Now it's always an error:

```pony
class Example
  new create() =>
    let self: Example ref = consume this
```

Remove the `consume`:

```pony
class Example
  new create() =>
    let self: Example ref = this
```
