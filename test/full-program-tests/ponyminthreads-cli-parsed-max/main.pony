// The runtime accepts --ponyminthreads=4294967295 as a number, then rejects
// it for being more than --ponymaxthreads, which shows the value it
// stored.
actor Main
  new create(env: Env) =>
    env.out.print("started")
