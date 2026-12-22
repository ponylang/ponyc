## Show the method name of a lambda type in errors

When an error showed the type of a lambda whose method isn't called `apply`, it left out the method's name. Two types that differ only by that name looked the same.

```pony
actor Main
  new create(env: Env) =>
    let f = @{foo(x: U32): U32 => x}
    let g: @{bar(U32): U32} = f
```

The error for this program said that `@{(U32): U32} val` isn't a subtype of `@{(U32): U32} val^`. It now says that `@{foo(U32): U32} val` isn't a subtype of `@{bar(U32): U32} val^`. A type whose method is `apply` is still shown without the name.

The documentation that `pony-doc` generates and the hover text from `pony-lsp` now show the name too.
