use @pony_exitcode[None](code: I32)

class C[A: Any val]
  fun apply(a: A): Bool =>
    let g = object fun g(x: A): A => x end
    (g == g) and not (g != g)

actor Main
  new create(env: Env) =>
    let p = object fun f(): U8 => 1 end
    let f = {() => None}

    let q = object
      new make() => None
      fun val one(): U8 => 1
    end
    let x: Any val = f
    let m: U8 = match x | p => 1 | f => 3 else 2 end

    if (p == p) and not (p != p) and (f == f) and not (f != f)
      and C[U8](1) and (q.make().one() == 1) and (q.make() == q) and (m == 3)
    then
      @pony_exitcode(1)
    end
