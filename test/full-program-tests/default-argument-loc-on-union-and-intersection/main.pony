// A call can omit an argument whose default is `= __loc` in every member of a
// union, or in one member of an intersection. The value is the location of the
// call, whichever method runs.

trait _T
  fun f(l: SourceLoc = __loc): USize

trait _V
  fun f(l: SourceLoc): USize

class _A is (_T & _V)
  new create() => None
  fun f(l: SourceLoc = __loc): USize => l.line()

class _B is _T
  new create() => None
  fun f(l: SourceLoc = __loc): USize => l.line() + 100

primitive _P
  fun first(): USize => __loc.line()
  fun tv(x: (_T & _V)): USize => x.f()
  fun vt(x: (_V & _T)): USize => x.f()
  fun union(x: (_A | _B)): USize => x.f()
  fun isect_param[X: (_V #read & _T #read)](x: X): USize => x.f()
  fun union_param[X: (_A #read | _B #read)](x: X): USize => x.f()

actor Main
  new create(env: Env) =>
    let lines =
      [ _P.tv(_A)
        _P.vt(_A)
        _P.union(_A)
        _P.union(_B)
        _P.isect_param[_A](_A)
        _P.union_param[_A](_A)
        _P.union_param[_B](_B) ]
    for line in lines.values() do
      env.out.print((line - _P.first()).string())
    end
