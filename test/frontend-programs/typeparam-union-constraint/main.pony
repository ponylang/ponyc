// A value of a type parameter whose constraint is a union: its methods can be
// called, and a value that fits every element can be used as a value of the type
// parameter.
class C
  var n: U8 = 1
  fun box get(): U8 => n
  fun ref inc() => n = n + 1

class D
  fun box get(): U8 => 5

primitive Call[A: (C trn | D box)]
  fun apply(x: A): U8 => x.get()

primitive Make[A: (C ref | C box)]
  fun apply(): A => C
  fun same(c: C ref): A => c

primitive Narrow[A: C #any]
  fun apply(c: C ref): U8 =>
    iftype A <: (C ref | C box) then
      let a: A = c
      a.get()
    else
      100
    end

actor Main
  new create(env: Env) =>
    env.out.print(Call[C trn](C).string())
    env.out.print(Call[D box](D).string())
    env.out.print(Make[C box]().get().string())
    let c: C ref = C
    let b = Make[C box].same(c)
    c.inc()
    env.out.print(b.get().string())
    env.out.print(Narrow[C box](c).string())
    env.out.print(Narrow[C val](c).string())
