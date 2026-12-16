## Fix compiler crashes and false rejections for tuple literals in unions

Previously, `ponyc` crashed during code generation when a tuple literal with a union-of-tuples target type appeared inside a tuple destructuring, inside an outer tuple variable or argument, or inside extra parentheses in an assignment or function call. `ponyc` could also produce wrong `match` results at runtime when a tuple literal appeared inside a multi-statement parenthesized block or inside a plain tuple nested within a union variant, or when its target type used a nested union type alias or included an empty interface. In addition, `ponyc` falsely rejected valid calls and partial applications that passed a tuple literal to a union-of-tuples parameter when the tuple contained an ephemeral `iso^` element, when auto-recovery applied to an `iso` receiver or constructor call, when the call appeared inside a `recover` block, or when a partial application captured the tuple.

`ponyc` now compiles these tuple literals without crashing, produces the right `match` results at runtime, and accepts valid calls, auto-recovered constructor calls, and partial applications that pass tuple literals to union-of-tuples parameters.

For example, the following program now compiles and runs:

```pony
class Boxed
  var a: ((U64, ((U8, U8) | String val)) | None) = None

actor Main
  fun tag take(x: ((U64, ((U8, U8) | String val)) | None)) =>
    None

  new create(env: Env) =>
    let b: Boxed ref = Boxed
    (b.a, _) = ((U64(1), (U8(2), U8(3))), "")
    b.a = (((U64(1), (U8(2), U8(3)))))
    take(((U64(1), (U8(2), U8(3)))))
```
