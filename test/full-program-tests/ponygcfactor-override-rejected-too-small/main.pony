// The runtime rejects RuntimeOptions.ponygcfactor = 0.5.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponygcfactor = 0.5
