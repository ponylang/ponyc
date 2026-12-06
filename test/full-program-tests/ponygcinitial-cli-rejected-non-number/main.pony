// The runtime rejects --ponygcinitial=abc before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
