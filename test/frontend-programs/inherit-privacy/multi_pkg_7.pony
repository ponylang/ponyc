use l2 = "l2"

class P43C is l2.P43X
  new create() => None
primitive P43Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-for-body-trait-and-subtrait",
    l2.P43Run(P43C))

class P44C is l2.P44X
  new create() => None
primitive P44Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-for-subtrait-and-body-trait",
    l2.P44Run(P44C))

class val P60C is l2.P60H
  new val create() => None
primitive P60Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-from-sibling-provides-entry-allowed",
    P60C.bar(P60C))
