use @pony_exitcode[None](code: I32)

// A condition needs the exact capability of each member, so `C val` doesn't
// meet `(C val & I box)`, although it is a subtype of both members.

interface I
  fun box n(): U8

class C
  fun box n(): U8 => 1

primitive P
  fun different[X: Any #any](): Bool =>
    iftype X <: (C val & I box) then true else false end

  fun same[X: Any #any](): Bool =>
    iftype X <: (C val & I val) then true else false end

class G[X: Any #any]
  fun met(): Bool => false
  fun met(): Bool iftype X <: (C val & I box) => true

actor Main
  new create(env: Env) =>
    let ok =
      (not P.different[C val]()) and P.same[C val]() and (not G[C val].met())
    @pony_exitcode(if ok then 1 else 0 end)
