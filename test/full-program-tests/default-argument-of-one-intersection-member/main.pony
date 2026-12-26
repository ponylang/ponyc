// A call on an intersection can omit an argument if one member's method has a
// default argument for it. The call can't run on an _OnlyV, which has the
// method of only the other member, without a default argument.

trait _T
  fun f(x: U8 = 1): String

trait _V
  fun f(x: U8): String

class _Both is (_T & _V)
  new create() => None
  fun f(x: U8 = 2): String => "both " + x.string()

class _OnlyV is _V
  new create() => None
  fun f(x: U8): String => "only " + x.string()

actor Main
  new create(env: Env) =>
    let tv: (_T & _V) = _Both
    let vt: (_V & _T) = _Both
    env.out.print(tv.f())
    env.out.print(vt.f())

    for v in [as _V: _Both; _OnlyV].values() do
      env.out.print(v.f(3))
      match v
      | let both: (_T & _V) => env.out.print(both.f())
      else
        env.out.print("not a _T")
      end
    end
