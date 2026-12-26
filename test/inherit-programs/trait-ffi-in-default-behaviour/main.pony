// A default behaviour of T calls a C function, and Main gets the behaviour.
// Expects 5.
use @llabs[I64](x: I64)

trait T
  fun env(): Env

  be go() => env().out.print(@llabs(-5).string())

actor Main is T
  let _env: Env

  new create(env': Env) =>
    _env = env'
    go()

  fun env(): Env => _env
