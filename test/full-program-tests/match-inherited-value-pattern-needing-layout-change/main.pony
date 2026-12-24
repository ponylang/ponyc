// The eq of each trait takes a (U8, Bool), and the value is one. The match type is
// a ((U8 | None), Bool), from a type argument or the narrower result of get. The
// pattern would need the tuple in another layout, which the compiler can't make
// yet (ponylang/ponyc#7775), so it doesn't match. With a (U8, Bool), it does.

trait FromTypeArg
  fun matches[A: Any val](x: A): String => match x | this => "eq" else "else" end
  fun eq(that: (U8, Bool)): Bool

class TypeArg is FromTypeArg
  new create() => None
  fun eq(that: ((U8 | None), Bool)): Bool => true

trait FromResult
  fun get(): Any val
  fun matches(): String => match get() | this => "eq" else "else" end
  fun eq(that: (U8, Bool)): Bool

class WideResult is FromResult
  new create() => None
  fun get(): ((U8 | None), Bool) => (U8(1), true)
  fun eq(that: ((U8 | None), Bool)): Bool => true

class SameResult is FromResult
  new create() => None
  fun get(): (U8, Bool) => (1, true)
  fun eq(that: ((U8 | None), Bool)): Bool => true

actor Main
  new create(env: Env) =>
    let wide: ((U8 | None), Bool) = (U8(1), true)
    env.out.print(TypeArg.matches[((U8 | None), Bool)](wide))
    env.out.print(TypeArg.matches[(U8, Bool)]((1, true)))
    env.out.print(WideResult.matches())
    env.out.print(SameResult.matches())
