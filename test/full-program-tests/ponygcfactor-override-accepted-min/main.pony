// The runtime accepts RuntimeOptions.ponygcfactor = 1.0.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponygcfactor = 1.0
