// The runtime rejects RuntimeOptions.ponysuspendthreshold = 1001.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponysuspendthreshold = 1001
