// A call of a bare method through a trait, an intersection or a type parameter
// can write some arguments and omit others. A bare method has no receiver, so
// its arguments are at other positions than those of an ordinary method.

trait val _T
  fun @f(a: U32, b: U32 = 1, c: U32 = 1): U32

trait val _V
  fun @f(a: U32, b: U32 = 1, c: U32 = 1): U32

primitive _One is (_T & _V)
  fun @f(a: U32, b: U32 = 2, c: U32 = 3): U32 => (a * 100) + (b * 10) + c

primitive _Two is (_T & _V)
  fun @f(a: U32, b: U32 = 4, c: U32 = 5): U32 => (a * 100) + (b * 10) + c

primitive _Call
  fun param[A: _T #read](t: A): String =>
    t.f(5).string() + " " + t.f(5 where c = 6).string()

actor Main
  new create(env: Env) =>
    for t in [as _T: _One; _Two].values() do
      env.out.print(t.f(5).string() + " " + t.f(5, 7).string() + " "
        + t.f(5 where c = 6).string())
    end
    for t in [as (_T & _V): _One; _Two].values() do
      env.out.print(t.f(5).string() + " " + t.f(5 where c = 6).string())
    end
    env.out.print(_Call.param[_One](_One) + " " + _Call.param[_Two](_Two))
