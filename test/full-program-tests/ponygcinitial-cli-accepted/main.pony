// The runtime accepts --ponygcinitial=20 and the program runs.
actor Main
  new create(env: Env) =>
    env.out.print("started")
