use p2 = "p2"

class P45C is p2.P45T2
primitive P45Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-from-intermediate-trait-package",
    P45C.f(p2.P45MakeH2()))
