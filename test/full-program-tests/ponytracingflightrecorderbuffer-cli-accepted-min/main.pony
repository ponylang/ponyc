// The runtime accepts --ponytracingflightrecorderbuffer=1 and the program runs.
actor Main
  new create(env: Env) =>
    env.out.print("started")
