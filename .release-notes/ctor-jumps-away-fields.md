## Fix rejection of constructors that return or raise an error on every path

The compiler rejected a constructor whose body returns or raises an error on every path, even when every path that returns defines every field. It reported `field left undefined in constructor`:

```pony
class D
  let x: U8

  new create(c: Bool) =>
    if c then
      x = 1
      return
    else
      x = 2
      return
    end
```

The same happened for a partial constructor whose body only raises an error, such as `new create() ? => error`. These constructors now compile. A `return` that leaves a field undefined is still an error. The compiler still reports `field left undefined in constructor` when the paths return from inside an exhaustive `match`, or from a `try` that has a `then` clause and no `else`.

Two related failures are fixed too. A partial constructor of a primitive or a struct whose every path returns or raises an error failed to compile with `Terminator found in the middle of a basic block`. A partial function or constructor whose body returns on every path and can't raise an error crashed the compiler instead of reporting that its signature is marked as partial.
