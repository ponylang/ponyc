use l = "lib"
use p3 = "p3"

class P38Bar is l.P38Foo[p3.P38M]
  new create() => None
primitive P38Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-method-of-trait-implemented-in-third-package",
      l.P38G.g[p3.P38M](p3.P38M))
    _P(env,
      "privacy-private-method-of-trait-implemented-in-third-package",
      P38Bar.f(p3.P38M))
