// One more than the largest flight recorder buffer size is rejected.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponytracingflightrecorderbuffer =
      ((USize.max_value() >> 1) / (USize(0).bitwidth() / 8)) + 2
