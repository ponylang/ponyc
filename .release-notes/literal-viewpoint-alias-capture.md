## Fix an error for an object literal that provides a trait through an alias with a viewpoint

If an object literal provided a trait through a type alias such as `type AliasT is box->T`, and a local variable outside of it had the name of one of the trait's methods, you got an error:

```pony
trait T
  fun foo(): U8 => 1

type AliasT is box->T

actor Main
  new create(env: Env) =>
    let foo: U8 = 2
    let o = object is AliasT
      fun bar(): U8 => foo()
    end
```

`ponyc` said "provided method 'foo' clashes with field", because it took `foo` for the local. It's now the method, as it is with `object is T`.
