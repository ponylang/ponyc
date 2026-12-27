use l = "lib"
use u = "ub"

trait B01Y is l.B01X

class B01C is B01Y
  new create() => None

primitive B01Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-body-from-other-trait-uses-its-package-alias",
      B01C.m[U8](3))
    _P(env,
      "name-binding-body-from-other-trait-uses-its-package-alias",
      u.B01Thing.name())

primitive B05Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-inherited-default-uses-lib-alias-over-main-alias",
      B05Bar.make())
    _P(env,
      "name-binding-inherited-default-uses-lib-alias-over-main-alias",
      u.B05Thing.name())

class B05Bar is l.B05Foo
