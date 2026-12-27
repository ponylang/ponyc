// With --ponynoscale and --ponymaxthreads=1, the minimum is one thread,
// scaling is inactive, and the runtime strips --pony* flags from env.args.
use "runtime_info"

actor Main
  new create(env: Env) =>
    let auth = SchedulerInfoAuth(env.root)
    env.out.print(Scheduler.schedulers(auth).string() + " "
      + Scheduler.minimum_schedulers(auth).string() + " "
      + Scheduler.scaling_is_active(auth).string() + " "
      + env.args.size().string())
