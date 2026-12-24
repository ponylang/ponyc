## Allow a viewpoint in the type of a `\c_api\` type alias

`ponyc` reported an error for a `\c_api\` type alias if its type had a viewpoint, even if that was a viewpoint of a single concrete type:

```pony
class Bar
  fun get(): I64 => 1

type \c_api\ Foo is val->Bar ref
```

```text
only type aliases for a single concrete type can be exported
```

`Foo` is now exported like any other alias for a class.
