// The runtime accepts --ponymaxthreads=+1
// and the program runs with one scheduler thread.
use "runtime_info"

actor Main
  new create(env: Env) =>
    env.out.print(Scheduler.schedulers(SchedulerInfoAuth(env.root)).string())
