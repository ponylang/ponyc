// `init` puts one value in each place of the array, so the value can't be an
// iso or a trn.
class C

actor Main
  new create(env: Env) =>
    Array[C iso].init(recover iso C end, 2)
    Array[C trn].init(recover trn C end, 2)
    Array[C box].init(recover trn C end, 2)
