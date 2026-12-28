actor Main
  new create(env: Env) =>
    let out: _SyncOut ref = _SyncOut
    RG01Run(out)
    RG02Run(out)
    RG03Run(out)
    RG04Run(out)
    RG05Run(out)
    RG06Run(out)
    out.print_all(env.out)
