// The runtime rejects --ponycdinterval=9 before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
