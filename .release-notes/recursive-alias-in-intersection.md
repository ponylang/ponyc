## Reject a recursive type alias that contains itself inside an intersection type

A recursive type alias that contains itself inside an `&` is now an error where you declare it. The alias can be a member of the `&`, or be in a type argument of a member. It can also get into the `&` through another alias, and a type argument counts even if that alias doesn't use it. An `&` written directly in the constraint of a lambda type's own type parameter, as in `{[A: (R & T val)](A)}`, is still allowed.

```pony
type Doc is (None | String | (Seq[Doc] val & ReadSeq[Doc] val))
```

`ponyc` accepted these aliases before, and code could use them. The rule is the same for every `&`, also for one like this, where both members are interfaces.

Use the alias without the `&` instead. Here, a `Seq` is a `ReadSeq` already, so one of the two is enough:

```pony
type Doc is (None | String | Seq[Doc] val)
```

If you need more than one interface, declare an interface that has all of them, and use that in the alias.
