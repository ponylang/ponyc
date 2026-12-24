// A call on an intersection of two traits uses a method that is combined from
// both. The type of its parameter is a union of theirs, here (U8 iso | U8 val).
// The sender and the actor have to agree on how that's passed.

trait tag A
  be number(x: U8 iso)
  be tuple(x: (U8 iso, String))

trait tag B
  be number(x: U8 val)
  be tuple(x: (U8 val, String))

actor C is (A & B)
  let _env: Env
  var _sum: U32 = 0

  new create(env: Env) =>
    _env = env

  be number(x: U8 tag) =>
    _sum = _sum + 1

  be tuple(x: (U8 tag, String)) =>
    if (_sum == 1) and (x._2 == "text") then _env.exitcode(1) end

actor Main
  new create(env: Env) =>
    let both: (B & A) = C(env)
    both.number(U8(3))
    both.tuple((U8(4), "text"))
