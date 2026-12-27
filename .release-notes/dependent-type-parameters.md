## Fix valid code rejected in an `iftype` when a constraint names the tested type parameter

Inside an `iftype` branch, the type parameter in the condition has a narrower constraint than outside of it. The constraint of another type parameter can name that one, as `B`'s does here:

```pony
class C
class Holder[X: C #any]

primitive P
  fun show[X: C box](holder: Holder[X] ref) => None

  fun apply[A: C #any, B: Holder[A] ref](b: B) =>
    iftype A <: C box then
      show[A](b)
    end
```

Before, only `A` got the narrower constraint. `B` was still a `Holder` of the `A` from outside the branch, so the call to `show` was an error: "argument not assignable to parameter". Passing `B` as a type argument along with `A`, or using a lambda type with a `B` in it, could be an error too.

Now `B` is a `Holder[A] ref` inside the branch, and this code compiles. When the constraint of `B` is `A` itself, a `B` is a `C box` in the branch too, so you can call the methods of `C` on it.

Some code with a `B` is now an error, as the same code with an `A` already was. For example, if `B`'s constraint is `A` and the condition is `A <: U8`, a `match` on a `B` with a case for a `U16` is an error, because that case never matches. A value that comes from a `B` and is used after the `iftype` might need a variable with a declared type, such as `let v: A = iftype ...`.
