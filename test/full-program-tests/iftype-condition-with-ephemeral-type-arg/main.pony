// A condition holds only for a type argument that the constraint after `<:`
// accepts, so an iso^ isn't an iso there. Each line has the results for one
// type argument: A, then A!, then A^ against iso, iso^, trn and trn^.
class C

primitive Which
  fun apply[A: C #any*](): String =>
    let a =
      iftype A <: C iso then "iso"
      elseif A <: C iso^ then "iso^"
      elseif A <: C trn then "trn"
      elseif A <: C trn^ then "trn^"
      else "other" end
    let aliased =
      iftype A! <: C iso then "iso"
      elseif A! <: C iso^ then "iso^"
      elseif A! <: C trn then "trn"
      elseif A! <: C trn^ then "trn^"
      else "other" end
    let ephemeral =
      iftype A^ <: C iso then "iso"
      elseif A^ <: C iso^ then "iso^"
      elseif A^ <: C trn then "trn"
      elseif A^ <: C trn^ then "trn^"
      else "other" end
    a + " " + aliased + " " + ephemeral

actor Main
  new create(env: Env) =>
    env.out.print(Which[C iso]())
    env.out.print(Which[C iso^]())
    env.out.print(Which[C trn]())
    env.out.print(Which[C trn^]())
    env.out.print(Which[C ref]())
    env.out.print(Which[C val]())
    env.out.print(Which[C tag]())
