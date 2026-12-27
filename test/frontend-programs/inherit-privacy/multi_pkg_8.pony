use p1 = "p1"
use p2 = "p2"

class P30C is p2.P30T2
  new create() => None
primitive P30Run
  fun apply(env: Env) => _P(env,
    "privacy-other-package-private-type-through-public-alias-allowed",
    P30C.f(p1.P30MakeH1()))

class P54C is p2.P54T2

primitive P54Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-argument-through-public-alias",
      P54C.say(p2.P54Make.h()))

// Do not reorder: P57C provides p2.P57T2 before p1.P57T1.
class P57C is (p2.P57T2 & p1.P57T1[p2.P57PubH])

primitive P57Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-argument-written-in-main-other-trait-first",
      P57C.say(p2.P57Make.h()))

// Do not reorder: P58C provides p1.P58T1 before p2.P58T2.
class P58C is (p1.P58T1[p2.P58PubH] & p2.P58T2)

primitive P58Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-argument-written-in-main-this-trait-first",
      P58C.say(p2.P58Make.h()))
