// T.m() builds an object literal whose k() returns v.string() where U8 is
// required. C provides T and is declared before it. Expects "function body
// isn't the result type" once, at the literal, with no note naming C.
class C is T
trait T
  fun m(): Any val =>
    let v: U8 = 1
    object val fun k(): U8 => v.string() end
actor Main
  new create(env: Env) => C.m()
