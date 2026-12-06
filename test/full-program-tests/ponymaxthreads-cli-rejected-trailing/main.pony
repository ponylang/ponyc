// The runtime rejects --ponymaxthreads=1x before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
