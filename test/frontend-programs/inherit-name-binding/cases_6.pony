use l = "lib"
use u = "ua"

primitive B16Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-lib-and-main-use-same-alias-name",
      B16Bar.make())
    _P(env,
      "name-binding-lib-and-main-use-same-alias-name",
      u.B16Thing.name() + "")

class B16Bar is l.B16Foo
