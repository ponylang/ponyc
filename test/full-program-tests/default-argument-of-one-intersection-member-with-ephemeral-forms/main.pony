// _OnlyV[_C iso] and _OnlyV[_C iso^] have one compiled f, which has no default
// argument. A call on the intersection can omit the argument, and it can't run
// on an _OnlyV, so the program compiles.

class _C

trait _T
  fun f(x: U8 = 1): String

trait _V
  fun f(x: U8): String

class _Both is (_T & _V)
  new create() => None
  fun f(x: U8 = 2): String => "both " + x.string()

class _OnlyV[A: Any #any*] is _V
  new create() => None
  fun f(x: U8): String => "only " + x.string()

actor Main
  new create(env: Env) =>
    let vs = [as _V: _Both; _OnlyV[_C iso]; _OnlyV[_C iso^]]
    for v in vs.values() do
      match v
      | let both: (_T & _V) => env.out.print(both.f())
      else
        env.out.print(v.f(3))
      end
    end
