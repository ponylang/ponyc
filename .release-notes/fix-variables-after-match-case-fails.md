## Fix which variables have a value after a `match` case fails

A pattern in a `match` can consume a variable, and the guard or a later element of a tuple pattern can assign the variable again. If the case failed before that assignment, the variable was still consumed. `ponyc` treated the variable as if it had a value, so later cases, the `else` clause and the code after the `match` could use it. A program could then have two `iso` references to one object:

```pony
class A

actor Main
  var _b: (A iso | None) = None

  new create(env: Env) =>
    var a: A iso = A
    match U32(1)
    | keep(consume a) if (a = A; true) => None
    else
      // `keep` returned 2, so the guard didn't run.
      let c: A iso = consume a
    end

  fun ref keep(a': A iso): U32 =>
    _b = consume a'
    2
```

This is now an error: "can't use a consumed local or field in an expression". In a loop, it can also be "identifier 'a' is consumed when the loop exits".

`ponyc` now also rejects some programs that were safe. One kind has a pattern that matches every value of its type, such as `(keep(consume a); None)`. In the other kind, the later code is a case for values of another type. To fix such a program, assign the variable in the same element that consumes it.

Before:

```pony
| keep(consume a) if (a = A; true) => None
```

After:

```pony
| (let n = keep(consume a); a = A; n) => None
```

`ponyc` also rejected some valid programs that have a case with a guard and no pattern. The guard of such a case always runs before a later case or the `else` clause does. But if they used a variable that the guard assigns, `ponyc` reported "can't use an undefined variable in an expression", or "can't use a consumed local or field in an expression" for a variable that was consumed before the `match`. Now they can use that variable, or a field that the guard assigns in a constructor. They can also use `this` as a complete object if every field has a value by then.

```pony
actor Main
  new create(env: Env) =>
    var count: USize
    match env.args.size()
    | if (count = env.vars.size(); count == 0) => None
    else
      env.out.print(count.string())
    end
```
