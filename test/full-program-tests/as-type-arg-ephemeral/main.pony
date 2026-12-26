// `make() as A^` with `A = C iso^` or `C trn^` checks the ephemeral operand
// directly against the ephemeral target, so matching values succeed and `None`
// raises `error`.
class C
  var n: U64 = 0

primitive P
  fun f[A: #any*](make: {(): (A^ | None)} val): A^ ? =>
    make() as A^

actor Main
  new create(env: Env) =>
    try
      let v: C val = P.f[C iso^]({(): (C iso^ | None) => recover iso C end })?
      env.out.print("iso " + v.n.string())
    else
      env.out.print("iso err")
    end

    try
      let r: C ref = P.f[C trn^]({(): (C trn^ | None) => recover trn C end })?
      r.n = 7
      env.out.print("trn " + r.n.string())
    else
      env.out.print("trn err")
    end

    try
      let _: C val = P.f[C iso^]({(): (C iso^ | None) => None })?
      env.out.print("none ok")
    else
      env.out.print("none err")
    end
