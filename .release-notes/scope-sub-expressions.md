## End a local declared in a sub-expression where that sub-expression ends

A local declared in a sub-expression is now visible only in that sub-expression. Before, it stayed visible in the rest of the enclosing block.

A sub-expression is a parenthesized sequence, a call argument or a named argument, a tuple element, a field initialiser, the condition of an `if` or a `while`, the operand or a guard of a `match`, a sequence in a `match` value pattern, the iterator of a `for`, or the initialiser of a `with`. A sub-expression inside a default argument, a lambda's capture value or an object literal's field initialiser follows the same rule.

For example:

```pony
actor Main
  new create(env: Env) =>
    let y: U64 = (let x: U64 = 1; x + 1)
    env.out.print((x + y).string())
```

This compiled, and `x` was still in scope on the last line. It is now an error: `can't find declaration of 'x'`. The error also points at the declaration of `x`.

To keep using the local, declare it in the enclosing block:

```pony
actor Main
  new create(env: Env) =>
    let x: U64 = 1
    let y: U64 = x + 1
    env.out.print((x + y).string())
```

A local declared in a condition is not visible in the body:

```pony
actor Main
  new create(env: Env) =>
    if (let n = env.args.size(); n > 1) then
      env.out.print(n.string())
    end
```

Before, this compiled. It is now an error: `can't find declaration of 'n'`. Declare `n` before the `if`:

```pony
actor Main
  new create(env: Env) =>
    let n = env.args.size()
    if n > 1 then
      env.out.print(n.string())
    end
```

A parenthesized declaration with no value ends at the closing parenthesis too:

```pony
actor Main
  new create(env: Env) =>
    (var c: U8)
    c = 1
    env.out.print(c.string())
```

Before, this compiled. It is now an error: `can't find declaration of 'c'`. Without the later uses, `(var c: U8)` alone is also an error: `Local variable c is not assigned a value in all code paths`. Remove the parentheses:

```pony
actor Main
  new create(env: Env) =>
    var c: U8
    c = 1
    env.out.print(c.string())
```

The same applies to `(var a: U8, var b: U8)` with no assignment. Write `(var a: U8, var b: U8) = (1, 2)`.

A local declared in a sequence in a `match` value pattern is no longer visible in the guard or the body of the case:

```pony
match (U32(1), U32(2))
| (let k: U32 = 5; U32(1), U32(2)) if k == 5 => env.out.print(k.string())
end
```

Before, this compiled. It is now an error: `can't find declaration of 'k'`. Declare `k` before the `match`:

```pony
let k: U32 = 5
match (U32(1), U32(2))
| (U32(1), U32(2)) if k == 5 => env.out.print(k.string())
end
```

Tuple destructuring (`(let a, let b) = f()`), `match` pattern captures, `for` variables and `with` variables are unchanged: each still declares its name where it did before.

A `consume` or an assignment to an outer variable inside a sub-expression still takes effect after it.

Sub-expressions that are next to each other can now use the same name, and a name is free again once its sub-expression ends:

```pony
let a: U64 = (let t: U64 = 1; t) + (let t: U64 = 2; t)
let t: U64 = a
```

Before, this failed with `can't reuse name 't'`.

A local declared in a field initialiser of a class, actor or struct is no longer visible in a later initialiser or in a constructor:

```pony
class Counter
  let start: U64 = (let x: U64 = 10; x * 2)
  let next: U64 = x + 1

  new create() =>
    None
```

Before, this compiled. It is now an error: `can't find declaration of 'x'`. Give the value its own field, or compute it again:

```pony
class Counter
  let base: U64 = 10
  let start: U64 = base * 2
  let next: U64 = base + 1

  new create() =>
    None
```

A field initialiser is its own scope and isn't nested in a constructor, so a constructor can use a name that an initialiser declares:

```pony
class Counter
  let start: U64 = (let x: U64 = 10; x * 2)

  new create(x: U64) =>
    None
```

Before, this failed with `can't reuse name 'x'`.
