## Fix a `Bool box` field not being accepted as a condition in a `fun box`

You can use a `Bool box` as a condition. If it was a field and you read it in a `fun box`, `ponyc` said "condition must be a Bool":

```pony
class Door
  let open: Bool box = true

  new create() => None

  fun state(): String =>
    if open then "open" else "closed" end
```

This compiles now. The same goes for the condition of a `while` and a `repeat`, and for the guard of a `match` case.
