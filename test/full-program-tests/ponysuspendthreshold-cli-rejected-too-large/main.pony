// The runtime rejects --ponysuspendthreshold=1001 before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
