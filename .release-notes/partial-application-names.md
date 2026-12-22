## Fix partial applications clashing with the names in a file

A partial application could fail to compile because of the names of the target method's parameters. This happened when a `use` alias in the file had the same name as a parameter, or a name that differs from it only by case. This program failed with "can't reuse name 'value'", and the error pointed at `Array.push` in the standard library:

```pony
use value = "collections"

actor Main
  new create(env: Env) =>
    let a = Array[U8]
    let f = a~push()
    f(1)
```

An alias called `apply` or `create` had the same effect on every partial application in the file. A method with a parameter called `apply` or `create` could not be partially applied at all.

All of these compile now. You can still pass a parameter by name when you call the result of a partial application, for example `f(where value = 1)`.

The arguments that you bind are no longer fields of the result. You could read them, and assign them to change what the next call passes. Both are now an error, "couldn't find 'first' in anonymous type". Before:

```pony
primitive Math
  fun sub(first: I64, second: I64): I64 => first - second

actor Main
  new create(env: Env) =>
    let f = Math~sub(10)
    env.out.print(f.first.string())
    f.first = 20
    env.out.print(f(1).string())
```

Keep the value in a variable of your own, and make another partial application for another value:

```pony
primitive Math
  fun sub(first: I64, second: I64): I64 => first - second

actor Main
  new create(env: Env) =>
    let first: I64 = 10
    env.out.print(first.string())
    let f = Math~sub(20)
    env.out.print(f(1).string())
```
