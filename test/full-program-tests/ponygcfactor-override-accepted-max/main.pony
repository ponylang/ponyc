// The runtime accepts the largest finite RuntimeOptions.ponygcfactor.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponygcfactor = F64.max_value()
