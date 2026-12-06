// A valid --ponycdinterval replaces an out-of-range override value, and the
// program runs.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponycdinterval = 5
