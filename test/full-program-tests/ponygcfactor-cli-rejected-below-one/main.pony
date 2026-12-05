// The runtime rejects --ponygcfactor 0.5 before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
