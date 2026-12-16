## Fix definite assignment check when a branch assigns and consumes a local

When an uninitialized `var` local was assigned and consumed in only some branches of an `if`, `ifdef`, `iftype`, `match`, `while`, `repeat`, or `try` expression, `ponyc` recorded it as consumed instead of unassigned after the expression. As a result, the definite assignment check passed even though the variable was not assigned on all code paths.

`ponyc` now rejects programs that assign and consume an uninitialized `var` local on only some paths without assigning it on the other paths or after the expression. For example, this program now fails to compile with `Local variable k is not assigned a value in all code paths`:

```pony
class iso K

primitive Sink
  fun apply(k: K iso) => None

actor Main
  new create(env: Env) =>
    var k: K iso
    if env.args.size() > 1 then
      k = K
      Sink(consume k)
    end
```

An exhaustive `match` without an `else` clause that assigns and consumes an uninitialized `var` local in one case and assigns it in the other cases is also now rejected, matching how `ponyc` already checks non-consumed locals until definite assignment accounts for exhaustive matches (tracked in [ponylang/ponyc#7112](https://github.com/ponylang/ponyc/issues/7112)).

To fix affected code, declare the variable inside the branch that uses it, initialize it at declaration, or assign it on every path.
