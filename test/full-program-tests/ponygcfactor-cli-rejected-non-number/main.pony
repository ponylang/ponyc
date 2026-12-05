// The runtime rejects --ponygcfactor abc before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
