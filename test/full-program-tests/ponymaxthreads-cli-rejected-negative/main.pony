// The runtime rejects --ponymaxthreads=-1 before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
