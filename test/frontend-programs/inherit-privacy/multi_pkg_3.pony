use l = "lib"
use "p2"

class P83M is l.P83Foo
  new create() => None
primitive P83Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-trait-literal-private-method-used-by-other-package-inheritors",
      P83M.go().string() + " " + P83P2.go().string())
