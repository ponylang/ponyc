// `_u64_tag_first` reaches `U64 tag` before reachability visits `Main.create`.
// Keep `C04C` first in `Main.create` so `C04T`'s methods are reached before
// any later case reaches `U64 val`.
// `C01LoopActor.run` chains `C07Act.ping` so causal messaging keeps stdout
// deterministic.
actor Main
  let _u64_tag_first: U64 tag = 3

  new create(env: Env) =>
    // Keep first: reaches C04T methods while U64 has ast_cap tag.
    env.out.print(
      "codegen-match-on-narrowed-call-result-reached-with-other-capability: " +
      C04C.w().string() + " " + C04C.e().string() + " " + C04C.a().string())

    let scratch = C02Foo
    env.out.print(
      "codegen-match-on-call-returning-class-reached-with-other-capability: " +
      C02C.w() + " " + C02C.a())

    let c3 = C03C
    let t3: C03T = C03C
    env.out.print(
      "codegen-match-on-narrowed-call-result: " +
      c3.w().string() + " " + c3.u() + " " + c3.s() + " " +
      C03N.w().string() + " " + C03N.u() + " " + C03N.s() + " " +
      C03D.w().string() + " " + C03D.u() + " " + t3.u())

    let n: U64 = if env.args.size() == 0 then 0 else 1000 end
    env.out.print(
      "signature-inherited-loop-calls-class-get-with-narrower-result: " +
      C05C.run(n).string())

    env.out.print(
      "default-argument-names-own-method-in-match-or-addressof: match " +
      C06D.eq().string() + " addressof " + C06P.f().string())

    C07C.ping(env.out)
    C07D.ping(env.out)
    C07P.ping(env.out)
    C07S.ping(env.out)
    let c7_a: C07T[U16] tag = C07C
    c7_a.ping(env.out)
    let c7_b: C07T[U8] tag = C07D
    c7_b.ping(env.out)
    let c7_lit =
      object is C07T[U16]
        fun tag ping(o: OutStream) =>
          o.print("signature-behavior-group-overridden-by-non-actors: literal")
      end
    c7_lit.ping(env.out)
    let c7_p: C07T[U16] tag = C07P
    c7_p.ping(env.out)

    env.out.print(
      "signature-struct-chain-with-type-arguments-as-receiver-accepted: " +
      C08S.k())
    env.out.print(
      "signature-struct-chain-with-type-arguments-called-on-accepted: " +
      C09S.k())
    env.out.print(
      "signature-struct-inherits-trait-default-body: " + C10S.n())
    let s11 = C11S
    env.out.print(
      "signature-struct-this-used-as-receiver-accepted: " +
      s11.f() + " " + s11.k() + " " + s11.c() + " | " +
      s11.sf() + " " + s11.sk() + " " + s11.sc())
    let s12 = C12S
    env.out.print(
      "signature-struct-using-this-as-receiver: " +
      s12.call_name() + " " + s12.quiet() + " " +
      s12.same().string() + " " + s12.differs().string() + " " +
      s12.hashed().string() + " " + s12.same_in_parens().string() + " " +
      s12.hashed_in_parens().string() + " " + s12.hashed_chain().string())
    env.out.print("types-of-inherited-methods-written-differently: " +
      C13.run() + " " + C13.bodies())

    C01LoopActor.run(env)
