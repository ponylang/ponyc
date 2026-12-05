// The runtime accepts --ponygcfactor=1e300 and the program runs.
actor Main
  new create(env: Env) =>
    env.out.print("started")
