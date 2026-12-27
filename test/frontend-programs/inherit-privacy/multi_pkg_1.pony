use "lib"

primitive _P12P is Stringable
  fun string(): String iso^ => "p".clone()
  fun extra(): String => "x"
class P12C is P12T
  fun foo(): _P12P => _P12P
primitive P12Run
  fun apply(env: Env) => _P(env,
    "privacy-inherited-body-calls-private-covariant-return",
    P12C.bar() + P12C.baz())

primitive _P14Q is Stringable
  fun string(): String iso^ => "q".clone()
primitive _P14M
  fun make(): _P14Q => _P14Q
class P14C is P14T[_P14M]
primitive P14Run
  fun apply(env: Env) => _P(env,
    "privacy-inherited-body-calls-through-private-type-argument",
    P14C.bar(_P14M))

class P19C2 is P19T
  new create() => None

primitive P19Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-inherited-default-calls-private-method-of-trait-package",
      P19C2.d())
