// The runtime rejects RuntimeOptions.ponyprintstatsinterval = 0.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponyprintstatsinterval = 0
