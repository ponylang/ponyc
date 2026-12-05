// The runtime rejects --ponygcinitial=99999999999999999999
// before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
