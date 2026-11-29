// Main's field reaches U64 as U64 tag before T's methods do. C's v returns a
// U64 val, so each match and the `as` take the U64 case. Expects "7 7 7".
trait T
  fun v(): (U64 | None)
  fun w(): U64 => match v() | let x: U64 => x else 0 end
  fun e(): U64 => match v() | None => 0 | let x: U64 => x end
  fun a(): U64 => try v() as U64 else 0 end

class C is T
  var n: U64 = 7
  fun v(): U64 => n

actor Main
  let _t: U64 tag = 3

  new create(env: Env) =>
    env.out.print(C.w().string() + " " + C.e().string() + " " +
      C.a().string())
