use m = "mid"

class B21Bar is m.B21Mid
primitive B21Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-partial-constructor-in-default-through-middle-package",
      B21Bar.make())
