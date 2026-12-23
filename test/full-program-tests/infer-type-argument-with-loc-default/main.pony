"""
A call that infers its type arguments and omits a `__loc` argument gets the
location of the call.
"""
class C[T: Any val]
  let loc: SourceLoc

  new create(value: T, loc': SourceLoc = __loc) =>
    loc = loc'

class D
  let loc: SourceLoc

  new create[T: Any val](value: T, loc': SourceLoc = __loc) =>
    loc = loc'

primitive P
  fun f[T: Any val](value: T, loc: SourceLoc = __loc): SourceLoc =>
    loc

  fun first[T: Any val](loc: SourceLoc = __loc, value: T): SourceLoc =>
    loc

  fun two[T: Any val](value: T, a: SourceLoc = __loc, b: SourceLoc = __loc)
    : (SourceLoc, SourceLoc)
  =>
    (a, b)

actor A
  let _env: Env

  new create(env: Env) =>
    _env = env

  be b[T: Any val](name: String, value: T, loc: SourceLoc = __loc) =>
    Show(_env, name, loc)

primitive Show
  fun apply(env: Env, name: String, loc: SourceLoc) =>
    env.out.print(name + " " + loc.type_name() + "." + loc.method_name() + " "
      + loc.line().string() + ":" + loc.pos().string())

actor Main
  new create(env: Env) =>
    Show(env, "written", P.f[U8](1))
    Show(env, "inferred", P.f(U8(1)))
    Show(env, "named", P.first(where value = U8(1)))
    (let a, let b) = P.two(U8(1))
    Show(env, "two a", a)
    Show(env, "two b", b)
    Show(env, "class", C(U8(1)).loc)
    Show(env, "constructor", D(U8(1)).loc)
    behaviours(env)

  fun behaviours(env: Env) =>
    let act = A(env)
    act.b("behaviour", U8(1))
    act.>b("chain", U8(1)).>b("chain again", U8(2))
