## Fix inferred struct type arguments being rejected

A `NullablePointer` needs a struct as its type argument, but the constructor call was an error unless you wrote that type argument:

```pony
struct S

primitive P
  fun written(s: S): NullablePointer[S] => NullablePointer[S](s)

  // Error: a struct cannot be used as a type argument
  fun inferred(s: S): NullablePointer[S] => NullablePointer(s)
```

Both compile now. The same goes for `Array.from_cpointer`, with a pointer to structs or to bare functions.

A `NullablePointer` can now also have a type argument such as `this->S`. That's the type of a struct field that you read in a `fun` without a `ref` or `val`.
