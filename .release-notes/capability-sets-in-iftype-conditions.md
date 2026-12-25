## Allow a capability set without a type in an iftype condition

The right side of an `iftype` condition can now be a capability set alone, such as `#share`. The condition then depends only on the capability of the type argument:

```pony
actor Mailbox[A: #send]
  be put(value: A) => None

primitive Broadcast
  fun apply[A: #send](value: A, first: Mailbox[A], second: Mailbox[A]) =>
    iftype A <: #share then
      first.put(value)
      second.put(value)
    else
      first.put(consume value)
    end
```

Two actors can have the same `val` or `tag`, so `Broadcast` sends it to both mailboxes. Only one actor can have an `iso`, so that goes to the first one. Before, you had to write `iftype A <: Any #share`. That condition is false for each type that isn't a subtype of `Any`, such as a `\nosupertype\` class.

You can combine a set with a type or with other sets, as in `iftype A <: (Stringable #read & #share)`, and use one for each element of a tuple, as in `iftype (A, B) <: (#send, #share)`.

With a `^`, a set has `iso^` in place of `iso`, and `trn^` in place of `trn`. `iftype A <: #send^` is true for `iso^`, `val` and `tag`. `iftype A <: #send` is true for `iso`, `val` and `tag`. `iftype A <: #send*` is true for all four. A `^` changes nothing for `#read`, `#share` and `#alias`.

If you remove the `Any` from `Any #send` or `Any #any`, the result can change. `Any #send` is also true for an `iso^`, and `Any #any` for an `iso^` or a `trn^`. `#send` and `#any` are false for these. So in a method with `[A: #any]`, `iftype A <: #any` is false when `A` is an `iso^`, although the constraint accepts it. To include `iso^` and `trn^`, use `#send*` or `#any*`.

This is only for the type parameters of a method. An `iftype` on a type parameter of a class gives one result for both `iso` and `iso^`, and one for both `trn` and `trn^`, unless the constraint has `#send*` or `#any*`. So `#send` can be false for an `iso` if the program also uses the class with an `iso^`.

A set says nothing about the type. So if a value of any type can meet the condition, as with `#share` or `(String val | #share)`, a value from the `then` branch has the type `A` after the `iftype`, and not a narrower one.

The `iftype` guard of a method can't have a capability set, with a type or without one.
