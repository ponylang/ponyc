// The runtime accepts RuntimeOptions.ponycdinterval = 10.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponycdinterval = 10
