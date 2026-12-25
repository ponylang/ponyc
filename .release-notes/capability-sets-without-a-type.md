## Allow a capability set without a type in a type parameter's constraint

The constraint of a type parameter can now be a capability set alone, such as `#send`. Before, you had to write a type in front of the set, as in `Any #send`, and that rejected each type that isn't a subtype of `Any`:

```pony
class \nosupertype\ Secret

actor Mailbox[A: #send]
  var _last: (A | None) = None

  be put(value: A) => _last = consume value

actor Main
  new create(env: Env) =>
    Mailbox[Secret iso].put(recover Secret end)
```

`Mailbox[Secret iso]` is an error with `[A: Any #send]`, because a `\nosupertype\` type is never an `Any`. It compiles with `[A: #send]`. In the same way, a type parameter without a constraint can be the type argument for `[A: #any]`, but not for `[A: Any #any]`.

You can also combine a set with a type or with other sets. `[A: (Stringable #read & #share)]` accepts only a `Stringable val`, because `val` is the only capability in both sets. `[A: (Array[U8] ref | #share)]` accepts an `Array[U8] ref`, or any type that is `val` or `tag`.

When the constraint is only a set, as in `[A: #send]`, it says nothing about the type. So `A` has no methods in the body, and it isn't a subtype of `Any`.

A capability set without a type doesn't accept an `iso^` or a `trn^` type argument, except for `#send*`, which accepts an `iso^`, and `#any*`, which accepts both. `[A: #any]` means the same as `[A]`, so it still accepts both.

A method whose type parameter has no constraint can now override one whose type parameter has a constraint, because it accepts every type argument that the other one does. That was an error before. It's still an error if the constraint has `#send*` or `#any*`.

An `iftype` condition can't have a set without a type yet.
