## Fix a compiler crash when matching a view of a view

A `match` or an `as` crashed the compiler if the operand had a type such as `this->(A->String box)` and the type parameter `A` could be a `tag`:

```pony
class Foo
  fun bad[A: Any #any](x: this->(A->String box)): String val =>
    match x
    | let v: String val => v
    else
      ""
    end
```

This program isn't safe, because `x` can be a `String box` that something else still changes. Now you get the error "this capture violates capabilities" for it.
