// The runtime accepts RuntimeOptions.ponytracingflightrecorderbuffer = 1.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponytracingflightrecorderbuffer = 1
