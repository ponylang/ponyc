## Don't merge generic lambda types that need different type arguments

If two types in a union have the same values, `ponyc` can merge them into one. It also did that for generic lambda types that you call in different ways, and for types that have such lambda types as type arguments. In this program, only one of the two lambda types has a default type argument. `ponyc` kept only one of the two types of the `if`, and which one depended on their order. So this program was an error, and it compiled with `if c then b else a end`:

```pony
type WithDefault is {[Z: Any val = U8](): None} val
type NoDefault is {[Z: Any val](): None} val

class val Holder[T: Any val]
  let handler: T
  new val create(handler': T) => handler = handler'

primitive Example
  fun run(c: Bool, a: Holder[WithDefault], b: Holder[NoDefault]) =>
    let holder = if c then a else b end
    holder.handler()
```

Now the union keeps both types, and the order doesn't matter. You can't read a field of a union, so the last line is an error. Give the value one of the two types:

```pony
    let holder: Holder[NoDefault] = if c then a else b end
    holder.handler[U8]()
```

`ponyc` now keeps two generic lambda types apart in these cases:

- Only one of them has a default for a type argument.
- Only one of them needs a concrete type argument, like `{[Z: String](Z)} val`, which needs one, and `{[Z: A](Z)} val` with an `A: Any val`, which doesn't.
- A call can infer a type argument from a parameter of only one of them. That's so if the type of the parameter in the other one is a type alias like `type Same[X] is X`.

This goes for the values of an `if` or a `match`, the elements of an array literal, unions that you write, and the results of a call on a union. Two structs that only differ in this way can't be in a union, so an `if` that gives one or the other is an error now.
