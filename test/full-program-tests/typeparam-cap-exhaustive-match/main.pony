// An exhaustive match with no else on a value whose capability a conversion
// changed. Code generation reifies the conversion, so a case matches.
class A
  var n: U64 = 5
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

  new create(env: Env) =>
    env.out.print(f[A iso](A).string())
    env.out.print(g[A iso](A).string())
    env.out.print(g[None](None).string())
