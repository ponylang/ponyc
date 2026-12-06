// The runtime rejects --ponyminthreads together with --ponynoscale.
actor Main
  new create(env: Env) =>
    env.out.print("started")
