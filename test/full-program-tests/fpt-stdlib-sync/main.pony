actor Main
  new create(env: Env) =>
    let out: _SyncOut ref = _SyncOut
    SS01Run(out)
    SS02Run(out)
    SS03Run(out)
    SS04Run(out)
    SS05Run(out)
    SS06Run(out)
    SS07Run(out)
    SS08Run(env, out)
    SS09Run(env, out)
    out.print_all(env.out)
