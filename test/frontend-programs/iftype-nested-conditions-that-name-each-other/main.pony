"""
Nested iftypes run the branch that the type arguments select, also when each
condition has the other's type parameter on its right side.
"""
trait T
class C is T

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
