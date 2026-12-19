## Fix compiler crash when a local declaration without an initialiser is used as a value

A `var` declaration without an initialiser has no value, but the compiler accepted one in a position that needs a value, as long as the variable was assigned later. The compiler then crashed:

```pony
actor Main
  new create(env: Env) =>
    var x: U8 + 1
    x = 3
    env.out.print(x.string())
```

The same crash happened for a declaration used, for example, as an array element, as the right side of an assignment, as the whole `if` or `while` condition or `match` guard, as an operand of `is`, `and`, `or`, or `as`, or inside a `match` value pattern:

```pony
actor Main
  new create(env: Env) =>
    match true
    | [var p: String].values().has_next() =>
      p = "ok"
      env.out.print(p)
    end
```

The compiler now rejects these programs with `can't use a local declaration without an initialiser as a value`. A declaration followed by more expressions, such as `while var x: U32; x = count; x < 3 do`, still compiles.

The new error also applies to code that the compiler does not generate, such as a method that nothing calls or an `ifdef` branch for another platform. Such code used to compile and now fails to compile. To fix it, give the variable an initialiser or declare it on its own line before you use it:

```pony
// Before
var x: U8 + 1
x = 3

// After
var x: U8 = 3
x + 1
```
