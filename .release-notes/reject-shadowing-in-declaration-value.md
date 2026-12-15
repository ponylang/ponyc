## Reject a declaration in a local's value that reuses the local's name

The value of a local's declaration is in the scope of that local. A local, a `match` capture, a `for` variable or a `with` variable declared in the value can't have the local's name, because that is shadowing, and Pony doesn't allow shadowing. Before, `ponyc` accepted the inner declaration when it was inside an `if`, `match`, `try`, `recover`, `with` or loop in the value. The most common case is a `match` capture:

```pony
actor Main
  new create(env: Env) =>
    let value: (U64 | None) = U64(3)
    let v: U64 =
      match value
      | let v: U64 => v
      | None => 0
      end
    env.out.print(v.string())
```

Before, this compiled. It is now an error:

```
Error:
main.pony:6:13: can't reuse name 'v'
      | let v: U64 => v
            ^
    Info:
    main.pony:4:5: 'v' is declared here, and the new name is in the value of this declaration
        let v: U64 =
        ^
```

Give the inner declaration another name:

```pony
    let v: U64 =
      match value
      | let v': U64 => v'
      | None => 0
      end
```

The same applies to a capture in a tuple pattern, as in `let r = match pair | (let r: U64, false) => r else 0 end`, to a local declared in any block of the value, such as `let x: U64 = if c then let x: U64 = 1; x + 1 else 2 end`, to a local declared in a condition or a `match` operand of the value, and to a `for` or `with` variable, as in `let i: None = for i in [as U64: 1; 2].values() do None end`. A name that differs from the local's name only by case is rejected too.

A lambda or an object literal in the value isn't affected: `let f = {(f: U64): U64 => f}` still compiles.
