actor Main
  new create(env: Env) =>
    let out: _SyncOut ref = _SyncOut
    MA01Run(out)
    MA02Run(env, out)
    MA03Run(out)
    MA04Run(out)
    MA05Run(out)
    MA06Run(out)
    MA07Run(out)
    MA08Run(out)
    MA09Run(out)
    MA10Run(out)
    MA11Run(env, out)
    MA12Run(out)
    MA13Run(out)
    MA14Run(out)
    MA15Run(out)
    out.print_all(env.out)
