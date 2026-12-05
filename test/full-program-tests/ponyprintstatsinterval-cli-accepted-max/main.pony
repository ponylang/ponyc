// The runtime accepts --ponyprintstatsinterval=4294967295 and the program runs.
actor Main
  new create(env: Env) =>
    env.out.print("started")
