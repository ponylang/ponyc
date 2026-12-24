// With A as C iso, the pattern would take a G[C iso] as a G[C iso^], which the
// match can't tell apart. swap would then give the object that g still has, as
// a second iso reference. So the case is left out and the match takes the else.
class C

class G[X: Any #any]
  var x: X
  new create(x': X) => x = consume x'
  fun ref boxed(): G[X!] => G[X!](x)
  fun ref swap(y: X): X^ => x = consume y

primitive P
  fun f[A: Any #any](g: G[A] ref): C iso^ =>
    match g
    | let h: G[C iso^] ref => h.boxed().swap(recover C end)
    else
      recover C end
    end

actor Main
  new create(env: Env) =>
    let g = G[C iso](recover C end)
    let a: C iso = P.f[C iso](g)
    let b: C iso = g.swap(recover C end)
    env.out.print(if a is b then "one object" else "two objects" end)
