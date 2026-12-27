use l2 = "lib2"

class B12C is l2.B12T2
  new create() => None
primitive B12Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-lambda-local-same-name-as-middle-package-alias",
      B12C.f() + " " + B12C.other().string())
