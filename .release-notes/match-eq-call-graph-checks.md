## Reject `match` patterns whose `eq` breaks a rule for calls

A `match` calls the `eq` method of a value in a pattern. The compiler didn't check that call like one that the program writes, so it accepted programs that are errors with `==`. This one could get two `iso` references to one object, because `eq` uses `c` while it's consumed:

```pony
class Holder
  var c: Cell iso = recover iso Cell end
  var leaked: (Cell iso | None) = None

  fun ref trigger() =>
    c =
      match (consume c, this)
      | (let a: Cell iso, this) => consume a
      else
        recover iso Cell end
      end

  fun ref eq(other: Holder box): Bool =>
    leaked = (c = recover iso Cell end)
    true
```

A pattern is now an error where a call of its `eq` is one:

- While a field is consumed, if `eq` can use the field.
- In a `_final`, if `eq` can send a message or create an actor. A program that created an actor there could crash.
- In a `\noalloc\` method, if the compiler can't tell which `eq` runs, and it might not be `\noalloc\`. Before, a release build could fail with an error about an indirect call.
- In the `runtime_override_defaults` method of `Main`, if the pattern isn't a primitive, or if its `eq` calls a method on something else. The program could crash when it started.

If the compiler can't tell which `eq` runs, it assumes that the method can break the rule, as it does for `==`. So some programs that worked are errors now. For example, a `_final` can't match a value against a pattern that has an interface as its type. A `match` that only tests types, with patterns such as `let x: Foo`, isn't affected.
