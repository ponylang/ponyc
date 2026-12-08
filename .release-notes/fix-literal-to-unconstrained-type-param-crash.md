## Fix a compiler crash when a lambda or array literal's expected type is an unconstrained type parameter

When an untyped lambda, an array literal, or an array literal's `values()` had an unconstrained type parameter as its expected type, the compiler crashed or hung. That includes a variable's type, a parameter's type, and a type parameter it was to infer:

```pony
class C[X]
  fun f() =>
    let a: X = [1; 2]
```

The compiler now reports an error instead. An unconstrained type parameter gives the literal no type to infer its elements or parameters from, so this example fails with "could not infer literal type, no valid types found".
