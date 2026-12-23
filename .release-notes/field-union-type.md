## Fix compiler crash on a field whose type is a union with a redundant member

The compiler crashed if a field had a union type with a member that adds nothing, and you used the field in a type that comes before the field's class. In this program, `(A & C)` adds nothing to `C`:

```pony
interface A
  fun a() => None

interface C
  fun c(): U32

class X
  fun c(): U32 => 5

actor Main
  new create(env: Env) =>
    env.out.print(Holder.x.c().string())

class Holder
  let x: ((A & C) | C) = X
```

It compiles now, wherever `Holder` is.

If the union was in a tuple, as in `var t: ((U8 | U8), U8)`, the program could compile. Then it read wrong values, crashed, or overwrote the fields after `t`.
