## Add the capability sets `#send*` and `#any*`

A type parameter constraint can now have the capability `#send*` or `#any*`. `#send*` is `#send` and `iso^`. `#any*` is `#any`, `iso^` and `trn^`. With them, you can write generic code for ephemeral values, such as the `String iso^` that an iterator makes:

```pony
interface Producer[A: Any #any*]
  fun ref next(): A ?

primitive Collect
  fun apply[A: Any #any*](from: Producer[A]): Array[A!] =>
    let all = Array[A!]
    try
      while true do
        let item: A! = from.next()?
        all.push(consume item)
      end
    end
    all
```

`Collect[String iso^](strings)` gives you an `Array[String iso]`.

A value of type `A` can be ephemeral here, so a variable, a field, a parameter or a pattern can't have the type `A`. Use `A!`, which is a `String iso` when `A` is a `String iso^`. A method can return an `A`. If you consume an `A!`, the result has a type that you can only write with a type alias. With `type Moved[A: Any #any*] is A^`, it's `Moved[A!]`.

You can use `A` as a type argument only for a type parameter that allows every capability that `A` can have. `Array[A]` is an error, and `Array[A!]` isn't.

An `iftype` expression can have the new sets on its right side, as in `iftype A <: Any #send* then`. If no capability that the condition leaves can be ephemeral, as in `iftype A <: Any val then` or `iftype A <: Any #share then`, a variable can have the type `A` in that branch. After `iftype A <: Any iso then`, `A` can still be an `iso^`. A condition on `A!` or `A^` doesn't change what `A` can be in the branch.

There can't be a space before the `*`.

## Fix `iftype` results for methods with an `iso^` or `trn^` type argument

If a program used the same generic method with a type argument such as `String iso` and with `String iso^`, both calls ran the same code, and `iftype` gave the same result in both:

```pony
primitive P
  fun is_ephemeral[A: String #any](): Bool =>
    iftype A <: String iso^ then true else false end
```

`P.is_ephemeral[String iso]()` and `P.is_ephemeral[String iso^]()` were both `true` or both `false`. The one that the compiler reached first decided which. Now the first is `false` and the second is `true`. This is only for the type parameters of a method. An `iftype` on a type parameter of a class still gives one result for both, unless the constraint has `#send*` or `#any*`.
