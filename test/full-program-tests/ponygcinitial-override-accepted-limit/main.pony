// The largest exponent, one less than the pointer width in bits, is accepted.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponygcinitial = USize(0).bitwidth() - 1
