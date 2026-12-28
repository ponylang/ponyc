// An exhaustive match with no else on a value whose capability a conversion
// changed. Code generation reifies the conversion, so a case matches.
//
// It also captures a value as a type parameter with a union constraint. The
// capture takes a value only when the type argument allows it.
class A
  var n: U64 = 5
  new iso create() => None

class B
  var n: U64 = 6
  new iso create() => None

class C
  new iso create() => None

actor Main
  fun f[T: A iso](x: T): U64 =>
    let y = consume val x
    match \exhaustive\ consume y
    | let a: A val => a.n
    end

  fun g[T: (A iso | None)](x: T): U64 =>
    let y = consume tag x
    match \exhaustive\ consume y
    | let a: A tag => 1
    | let n: None tag => 2
    end

  fun h[T: (B iso | None)](x: (T | None)): String =>
    match consume x
    | let y: T =>
      match consume y
      | let b: B => "T is B " + b.n.string()
      | None => "T is None"
      end
    | None => "None"
    end

  fun i[T: (C ref | String val)](x: (C iso | String val)): String =>
    match consume x
    | let y: iso->T => "matched"
    else
      "no match"
    end

  new create(env: Env) =>
    env.out.print(f[A iso](A).string())
    env.out.print(g[A iso](A).string())
    env.out.print(g[None](None).string())
    env.out.print(h[B iso](B))
    env.out.print(h[B iso](None))
    env.out.print(h[None](None))
    env.out.print(h[(B iso | None)](B))
    env.out.print(h[(B iso | None)](None))
    env.out.print(i[C ref](C))
    env.out.print(i[C ref]("s"))
    env.out.print(i[String val](C))
    env.out.print(i[String val]("s"))
