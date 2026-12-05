// The runtime rejects --ponygcfactor nan before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
