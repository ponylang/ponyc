// --ponynoscale on the command line replaces RuntimeOptions.ponyminthreads,
// and the program runs.
use "runtime_info"

actor Main
  new create(env: Env) =>
    env.out.print(
      Scheduler.scaling_is_active(SchedulerInfoAuth(env.root)).string())

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponyminthreads = 1
