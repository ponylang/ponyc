## Find types that match an interface without `is` in pony-lsp's Go to Implementation

Go to Implementation on an interface method also lists types that have the interface's methods but don't name it in an `is` clause.

```pony
interface Get[A]
  fun value(): A

class Example
  fun value(): U32 => 3
```

On `value` in `Get`, it lists `Example.value`, because `Example` implements `Get[U32]`. It doesn't list lambdas, or structs that don't name the interface in an `is` clause.

`pony-lsp` can only compare two types that are in the same compiled program. If the types are in packages that don't use each other, open a file in a package that uses both. After you change either package, save a file in the package that uses both.
