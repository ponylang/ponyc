use l = "lib"
use l2 = "l2"

class P40C is l.P40T[l2.P40Thing]
  new create() => None
primitive P40Run
  fun apply(env: Env) => _P(env,
    "privacy-private-return-type-reached-through-main-type-argument",
    P40C.bar(l2.P40Thing))

class P61C is (l.P61T[l2.P61Thing] & l2.P61Thing)
  new create() => None
primitive P61Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-from-type-argument-also-provided-allowed",
    P61C.bar(l2.P61Impl))

class P62C is l.P62T[l2.P62Thing]
  new create() => None
primitive P62Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-from-type-argument-method-alias-result-allowed",
    P62C.bar(l2.P62Thing))

class P63C is l.P63T[l2.P63Thing]
  new create() => None
primitive P63Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-from-type-argument-provides-result-allowed",
    P63C.bar(l2.P63Thing))

class val P64C is (l.P64T[P64C] & l2.P64H)
  new val create() => None
primitive P64Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-from-unrelated-provides-entry-allowed",
    P64C.bar(P64C))
