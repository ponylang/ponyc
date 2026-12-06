// The runtime accepts RuntimeOptions.ponysuspendthreshold = 0, the value when
// not set.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponysuspendthreshold = 0
