// The runtime rejects --ponytracingflightrecorderbuffer=1152921504606846977,
// one more than the limit on 64-bit, before the program starts.
actor Main
  new create(env: Env) =>
    env.out.print("started")
