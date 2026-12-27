class Origin

primitive P
  fun f[T: Origin iso, A: Any #any, B: Any #any](): T^->(A, B) ? => error

actor Main
  new create(env: Env) => None
