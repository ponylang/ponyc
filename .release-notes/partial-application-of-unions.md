## Allow `addressof` and partial application of a union's method if its parameter types combine

The members of a union can have a method that takes a different type in each of them. If none of those types fit every member, you couldn't partially apply the method, or take its address with `addressof`. Now you can if the types can be combined into one that fits every member. The new function takes that type. For a generic method, the types are compared with your type arguments in place, so they can also be the same type.

```pony
interface HasName
  fun name(): String
interface HasSize
  fun size(): USize

class A
  fun f(x: HasName ref): None => None
class B
  fun f(x: HasSize box): None => None

primitive Example
  fun apply(x: (A | B)) =>
    let g = x~f()
```

Here, `A` takes a `HasName ref` and `B` takes a `HasSize box`, so the parameter of `g` is a `(HasName ref & HasSize ref)`. If the types can't be combined, as with a `String` and a `U8`, or a `HasName ref` and a `HasName val`, it's still an error.
