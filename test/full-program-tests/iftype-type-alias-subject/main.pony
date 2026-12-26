"""
A type alias in the subject of an iftype condition or guard stands for the type
parameters in it, so each condition gives the same result as the one without
the alias.
"""
type Id[X: Any #any*] is X
type Aliased[X: Any #any*] is X!
type Consumed[X: Any #any*] is X^
type Pair[X: Any #any*, Y: Any #any*] is (X, Y)

trait val Specialized[A: Any #any]
  fun guarded(): Bool => false
  fun guarded(): Bool iftype Id[A] <: String val => true

  fun plain(): Bool => false
  fun plain(): Bool iftype A <: String val => true

class val Inherits[A: Any #any] is Specialized[A]

primitive P[A: Any #any]
  fun one(): (Bool, Bool) =>
    (iftype Id[A] <: String val then true else false end,
      iftype A <: String val then true else false end)

  fun aliased(): (Bool, Bool) =>
    (iftype Aliased[A] <: Any tag then true else false end,
      iftype A! <: Any tag then true else false end)

  fun two[B: Any #any](): (Bool, Bool) =>
    (iftype Pair[B, A] <: (U8, String val) then true else false end,
      iftype (B, A) <: (U8, String val) then true else false end)

  fun two_aliased[B: Any #any](): (Bool, Bool) =>
    (iftype Pair[B, A]! <: (Any tag, Any tag) then true else false end,
      iftype (B!, A!) <: (Any tag, Any tag) then true else false end)

  // The body of a literal goes through the passes later than the method's.
  fun in_literal(): (Bool, Bool) =>
    let o =
      object val
        fun alias_subject(): Bool =>
          iftype Aliased[A] <: Any tag then true else false end

        fun plain_subject(): Bool =>
          iftype A! <: Any tag then true else false end
      end
    (o.alias_subject(), o.plain_subject())

  fun consumed_in_literal(): (Bool, Bool) =>
    let o =
      object val
        fun alias_subject(): Bool =>
          iftype Consumed[A] <: String iso^ then true else false end

        fun plain_subject(): Bool =>
          iftype A^ <: String iso^ then true else false end
      end
    (o.alias_subject(), o.plain_subject())

actor Main
  var _code: I32 = 0
  var _test: I32 = 0

  new create(env: Env) =>
    check((true, true), P[String].one())
    check((false, false), P[U8].one())
    check((true, true), P[String].two[U8]())
    check((false, false), P[U8].two[String]())
    check((true, true), P[String iso].aliased())
    check((false, false), P[String ref].aliased())
    check((true, true), P[String iso].in_literal())
    check((false, false), P[String ref].in_literal())
    check((true, true), P[String iso].two_aliased[String iso]())
    check((false, false), P[String iso].two_aliased[String ref]())
    check((true, true), P[String iso].consumed_in_literal())
    check((false, false), P[String val].consumed_in_literal())
    check((true, true),
      (Inherits[String].guarded(), Inherits[String].plain()))
    check((false, false), (Inherits[U8].guarded(), Inherits[U8].plain()))
    env.exitcode(_code)

  fun ref check(expected: (Bool, Bool), actual: (Bool, Bool)) =>
    // The exit code is the number of the first check that fails.
    _test = _test + 1

    if (_code == 0) and
      ((expected._1 != actual._1) or (expected._2 != actual._2))
    then
      _code = _test
    end
