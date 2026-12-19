class val Tag
  let label: String

  new val create(l: String) =>
    label = l

actor Main
  new create(env: Env) =>
    let v1: ((Tag, (Tag, U8)) | (Tag, (U8, U8)) | None) =
      (Tag("a"), (Tag("b"), U8(1)))
    try
      (let x, let y) = v1 as (Tag, (Tag, _))
      env.out.print("unwrap-match " + x.label + " " + y.label)
    else
      env.out.print("unwrap-match FAIL")
    end

    let v1_miss: ((Tag, (Tag, U8)) | (Tag, (U8, U8)) | None) =
      (Tag("a"), (U8(1), U8(2)))
    try
      (let x, let y) = v1_miss as (Tag, (Tag, _))
      env.out.print("unwrap-miss FAIL " + x.label + " " + y.label)
    else
      env.out.print("unwrap-miss error")
    end

    let v2_ok: ((Tag, (U8, String)) | (Tag, U8) | (Tag, (U8, String, Bool))) =
      (Tag("c"), (U8(2), "x"))
    try
      let x: Tag = v2_ok as (Tag, (_, _))
      env.out.print("all-dc-match " + x.label)
    else
      env.out.print("all-dc-match FAIL")
    end

    let v2_nontuple: ((Tag, (U8, String)) | (Tag, U8) |
      (Tag, (U8, String, Bool))) = (Tag("c"), U8(2))
    try
      let x: Tag = v2_nontuple as (Tag, (_, _))
      env.out.print("all-dc-nontuple FAIL " + x.label)
    else
      env.out.print("all-dc-nontuple error")
    end

    let v2_arity: ((Tag, (U8, String)) | (Tag, U8) |
      (Tag, (U8, String, Bool))) = (Tag("c"), (U8(2), "x", true))
    try
      let x: Tag = v2_arity as (Tag, (_, _))
      env.out.print("all-dc-arity FAIL " + x.label)
    else
      env.out.print("all-dc-arity error")
    end

    let v3: ((U8, (Tag, String)) | None) = (U8(3), (Tag("d"), "y"))
    try
      let x: Tag = v3 as (_, (Tag, _))
      env.out.print("double-unwrap " + x.label)
    else
      env.out.print("double-unwrap FAIL")
    end

    let v4: ((Tag, (Tag, U8, Tag)) | None) =
      (Tag("e"), (Tag("f"), U8(4), Tag("g")))
    try
      (let x, (let y, let z)) = v4 as (Tag, (Tag, _, Tag))
      env.out.print("multi-inner " + x.label + " " + y.label + " " + z.label)
    else
      env.out.print("multi-inner FAIL")
    end

    let v5: ((U8, ((Tag, (U8, String)), (String, (Tag, Bool)))) | None) =
      (U8(5), ((Tag("h"), (U8(6), "z")), ("w", (Tag("i"), false))))
    try
      (let x, let y) = v5 as (_, ((Tag, (_, _)), (_, (Tag, _))))
      env.out.print("deep " + x.label + " " + y.label)
    else
      env.out.print("deep FAIL")
    end

    let v6_ok: Any val = (Tag("j"), (U8(7), "k"))
    try
      let x: Tag = v6_ok as (Tag, (_, _))
      env.out.print("any-all-dc-match " + x.label)
    else
      env.out.print("any-all-dc-match FAIL")
    end

    let v6_miss: Any val = (Tag("j"), U8(7))
    try
      let x: Tag = v6_miss as (Tag, (_, _))
      env.out.print("any-all-dc-miss FAIL " + x.label)
    else
      env.out.print("any-all-dc-miss error")
    end
