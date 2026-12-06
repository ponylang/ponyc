// The runtime rejects RuntimeOptions.ponynoscale with ponyminthreads = 1.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponynoscale = true
    rto.ponyminthreads = 1
