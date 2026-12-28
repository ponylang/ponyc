## Add `AST.explicit_capability` to `pony_compiler`

`AST` in the `pony_compiler` library has a new method, `fun box explicit_capability(): (String | None)`. It's for a reference to a type parameter, and gives you its capability if the type parameter's constraint doesn't already give it that one:

```pony
class Example[T: Any #any, V: Any val]
  // None
  fun plain(x: T) => None

  // "val"
  fun changed(x: T val) => None

  // None, because `V val` is the same type as `V`
  fun same(x: V val) => None
```

You can use it to print a type:

```pony
use "pony_compiler"

primitive CapabilitySuffix
  fun apply(type_ast: AST box): String =>
    match type_ast.explicit_capability()
    | let cap: String => " " + cap
    else
      ""
    end
```

It returns `None` for any other node. A `^` or `!` isn't included. The program must be compiled to at least `PassTraits`.
