// RuntimeOptions.ponyminthreads = 0 is the same as not setting it.
use "runtime_info"

actor Main
  new create(env: Env) =>
    env.out.print(
      Scheduler.scaling_is_active(SchedulerInfoAuth(env.root)).string())

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponynoscale = true
    rto.ponyminthreads = 0
