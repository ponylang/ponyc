use l = "lib"
use c = "collections"

class B11Bar is l.B11Foo
  new create() => None
primitive B11Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-lambda-local-same-name-as-inheritor-package-alias",
      B11Bar.f() + c.Map[String, U8].size().string())
