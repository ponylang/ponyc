// The runtime rejects --ponyprintstatsinterval=0 before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
