type Fn is @{(U8): U8}

type FnTag is Fn tag

actor Main
  new create(env: Env) =>
    let f: Fn = @{(x: U8): U8 => x + 10 }
    let fv: Fn val = f
    let fb: Fn box = f
    let ft: Fn tag = f
    let ft2: FnTag = f
    let f2: Fn = f
    let c: Fn val = consume tag f2
    let r: Fn val = recover tag f end
    let total = fv(1) + fb(2) + ft(3) + ft2(4) + c(5) + r(6)

    if total != 81 then
      env.exitcode(1)
      env.out.print("expected 81, got " + total.string())
    end
