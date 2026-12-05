// The runtime rejects --ponygcfactor 1.0x before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
