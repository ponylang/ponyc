// The compiler gives the method for a call on an intersection to each type that
// fits one member. The lambdas here fit only _All or _AllLoc. They have no
// default argument for `y` that the call could use, so they get a method that
// nothing calls.
interface _All
  fun apply(x: U8, y: U8): U8

interface _Omits
  fun apply(x: U8 = 1, y: U8 = 1): U8

interface _AllLoc
  fun apply(x: U8, y: SourceLoc): U8

interface _OmitsLoc
  fun apply(x: U8 = 1, y: SourceLoc = _Where()): U8

primitive _Where
  fun apply(l: SourceLoc = __loc): SourceLoc => l

class val _C
  new val create() => None
  fun f(x: U8 = 5, y: U8): U8 => x + y
  fun loc(x: U8 = 5, y: SourceLoc = __loc): U8 => x

class _D
  new create() => None
  fun apply(x: U8 = 4, y: U8 = 2): U8 => x + y

class _DLoc
  new create() => None
  fun apply(x: U8 = 4, y: SourceLoc = _Where()): U8 => x

actor Main
  new create(env: Env) =>
    let a: _All = _C~f()
    let b: (_All & _Omits) = _D
    let c: (_Omits & _All) = _D
    env.out.print(a(1, 2).string() + " " + b(3).string() + " " + b().string()
      + " " + c().string())
    let d: _AllLoc = _C~loc()
    let e: (_AllLoc & _OmitsLoc) = _DLoc
    let f: (_OmitsLoc & _AllLoc) = _DLoc
    env.out.print(d(1, _Where()).string() + " " + e(3).string() + " "
      + e().string() + " " + f().string())
