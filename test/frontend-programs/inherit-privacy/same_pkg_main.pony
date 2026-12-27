trait P06CounterIncrementer
  fun _current_counter_value(): U64
  fun ref _set_counter_value(v: U64)
  fun ref _increment_counter() =>
    let v = _current_counter_value() + 1
    _set_counter_value(v)

class P06Counter is P06CounterIncrementer
  var _counter: U64 = 1
  fun _current_counter_value(): U64 => _counter
  fun ref _set_counter_value(v: U64) => _counter = v
  fun ref bump(): U64 => _increment_counter(); _counter

primitive P06Run
  fun apply(env: Env) => _P(env,
    "privacy-default-calls-private-methods-in-same-package",
    P06Counter.bump().string())

primitive P39Run
  fun apply(env: Env) => _P(env,
    "privacy-private-primitive-from-other-file-same-package",
    _P39P.m())

primitive P41Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-across-files-of-one-package",
    _P41P.name())
