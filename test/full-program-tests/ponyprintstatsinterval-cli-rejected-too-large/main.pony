// The runtime rejects --ponyprintstatsinterval=4294967296
// before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
