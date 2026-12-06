// An exponent equal to the pointer width in bits is rejected.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponygcinitial = USize(0).bitwidth()
