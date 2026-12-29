"""
The type arguments select the branch or the specialization, also when each
condition has the other's type parameter on its right side.
"""
trait T
class C is T

interface val Show
  fun show(): String

primitive One is Show
  fun show(): String => "one"

primitive Two is Show
  fun show(): String => "two"

primitive P
  fun both[A: T #any, B: T #any](): String =>
    iftype A <: B then
      iftype B <: A then "same" else "narrower" end
    else
      "other"
    end

  fun aliased[A: C #any*, B: C #any*](): String =>
    iftype A! <: B then
      iftype B! <: A then "both" else "first" end
    else
      "none"
    end

  // B and E also get a new constraint when A gets one.
  fun chained[A: C #any*, B: A, E: B](): String =>
    iftype B! <: (E | C tag) then
      iftype A <: C tag then "tag" else "not tag" end
    else
      "other"
    end

  fun in_one_condition[A: T #any, B: T #any](): String =>
    iftype (A, B) <: (B, A) then "same" else "other" end

  fun in_one_guard[A: T #any, B: T #any](): String => "other"
  fun in_one_guard[A: T #any, B: T #any](): String
    iftype A <: B and B <: A
  =>
    "same"

  fun shown[A: Any val, B: A](a: A, b: B): String => "none"
  fun shown[A: Any val, B: A](a: A, b: B): String
    iftype A <: B and B <: Show
  =>
    a.show() + b.show()

  fun part[A: Any val, B: (A | None)](a: A): String =>
    match iftype A <: B then a else None end
    | None => "not a part"
    else
      "part"
    end

  fun in_literal[A: T #any, B: T #any](): String => "other"
  fun in_literal[A: T #any, B: T #any](): String iftype A <: B =>
    {(): String => iftype B <: A then "same" else "narrower" end }()

primitive Guarded[A: C #any*, B: A, E: B]
  fun apply(): String => "other"
  fun apply(): String iftype B! <: (E | C tag) =>
    iftype A <: C tag then "tag" else "not tag" end

actor Main
  new create(env: Env) =>
    env.out.print(P.both[C val, C val]())
    env.out.print(P.both[C val, T val]())
    env.out.print(P.both[T val, C val]())
    env.out.print(P.both[C val, C ref]())

    env.out.print(P.aliased[C val, C val]())
    env.out.print(P.aliased[C iso, C tag]())
    env.out.print(P.aliased[C iso^, C iso]())
    env.out.print(P.aliased[C ref, C val]())

    env.out.print(P.chained[C tag, C tag, C tag]())
    env.out.print(P.chained[C iso, C iso, C iso]())
    env.out.print(P.chained[C val, C val, C val]())
    env.out.print(P.chained[C trn, C trn, C trn]())
    env.out.print(Guarded[C tag, C tag, C tag]())
    env.out.print(Guarded[C iso, C iso, C iso]())
    env.out.print(Guarded[C trn, C trn, C trn]())

    env.out.print(P.in_one_condition[C val, C val]())
    env.out.print(P.in_one_condition[C val, T val]())
    env.out.print(P.in_one_guard[C val, C val]())
    env.out.print(P.in_one_guard[T val, C val]())
    env.out.print(P.shown[One, One](One, One))
    env.out.print(P.shown[(One | Two), One](Two, One))
    env.out.print(P.shown[(One | Two), (One | Two)](Two, One))
    env.out.print(P.shown[U8, U8](1, 2))
    env.out.print(P.part[U8, (U8 | None)](1))
    env.out.print(P.part[U8, None](1))
    env.out.print(P.in_literal[C val, C val]())
    env.out.print(P.in_literal[C val, T val]())
    env.out.print(P.in_literal[C val, C ref]())
