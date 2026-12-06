// The runtime rejects --ponygcinitial=-1 before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
