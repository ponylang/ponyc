// With RuntimeOptions.ponynoscale and ponymaxthreads = 1, the minimum is one
// thread.
use "runtime_info"

actor Main
  new create(env: Env) =>
    let auth = SchedulerInfoAuth(env.root)
    env.out.print(Scheduler.schedulers(auth).string() + " "
      + Scheduler.minimum_schedulers(auth).string())

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponynoscale = true
    rto.ponymaxthreads = 1
