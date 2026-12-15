## Reject type parameters that shadow an unused enclosing type parameter

A type parameter can't have the same name as an enclosing type parameter, or a name that differs from one only by case. The compiler didn't report this when the lambda type or literal that declares the inner type parameter didn't also use the enclosing one. This affected lambda types, including lambda types in a type parameter's constraint or default and in a type alias. It also affected lambda and object literals nested inside another literal. Programs like these used to compile:

```pony
class C[Foo]
  fun f(cb: {[FOO](FOO): FOO}) => None

class D[Foo]
  fun f() =>
    {() => {[FOO]() => None}}
```

Now they're rejected with the same error the compiler reports for any other type parameter that shadows an enclosing one:

```text
can't reuse name 'FOO'
    previous use of 'FOO' differs only by case
```

A type parameter's default can name the type parameters before it, so a lambda type in the default can't reuse their names. `class C[A, B = {[A](): None}]` is now rejected.
