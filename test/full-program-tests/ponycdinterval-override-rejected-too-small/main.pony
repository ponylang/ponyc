// The runtime rejects RuntimeOptions.ponycdinterval = 9.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponycdinterval = 9
