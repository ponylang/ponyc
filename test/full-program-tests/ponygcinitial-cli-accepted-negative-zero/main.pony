// The runtime accepts --ponygcinitial=-0 and the program runs.
actor Main
  new create(env: Env) =>
    env.out.print("started")
