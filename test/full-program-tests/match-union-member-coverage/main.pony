use @pony_exitcode[None](code: I32)

// Each union pattern below has a member that would need a capability the
// operand doesn't have, and another member that matches every value of the
// operand's type that the first member could match. Each check sets one bit of the exit code.

trait T1
trait T2
class C is (T1 & T2)

primitive SameClass
  fun apply(s: String ref): Bool =>
    match s
    | let x: (String ref | String val) => x is s
    end

primitive TraitMember
  fun apply(c: C ref): Bool =>
    match c
    | let x: (T1 box | T2 val) => x is c
    end

primitive Cast
  fun apply(v: (String ref | U8)): Bool =>
    try
      let x = v as (String ref | String val)
      match v
      | let s: String ref => x is s
      else
        false
      end
    else
      v is U8(0)
    end

primitive TupleElement
  fun apply(t: (String ref, U8)): Bool =>
    match t
    | (let a: (String ref | String val), let b: U8) => (a is t._1) and (b == 7)
    end

primitive EachAlternative
  fun apply(v: (C ref | U8)): U8 =>
    match v
    | let x: (T1 box | T2 val) => 1
    else
      2
    end

actor Main
  new create(env: Env) =>
    var code: I32 = 0
    let s = String

    if SameClass(s) then code = code or 1 end
    if TraitMember(C) then code = code or 2 end
    if Cast(s) and Cast(U8(0)) then code = code or 4 end
    if TupleElement((s, 7)) then code = code or 8 end
    if (EachAlternative(C) == 1) and (EachAlternative(U8(3)) == 2) then
      code = code or 16
    end

    @pony_exitcode(code)
