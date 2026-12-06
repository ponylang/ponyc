// The runtime rejects --ponymaxthreads=99999999999 before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
