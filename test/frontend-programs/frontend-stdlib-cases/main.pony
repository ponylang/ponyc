actor Main
  new create(env: Env) =>
    let collector = _Collector(env, 1)
    let out: _SyncOut ref = _SyncOut
    SC01Run(out)
    SC02Run(out)
    SC03Run(out)
    SC04Run(out)
    SC05Run(collector)
    SC06Run(out)
    SC07Run(out)
    SC08Run(out)
    SC09Run(out)
    SC10Run(out)
    SC11Run(out)
    collector.sync_done(out.into_val())
