use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// S[String trn!] is S[String box], so the garbage collector must trace a
// value made as the first and held as the second. The program also uses
// S[String trn], which is another type. If that one shares a type descriptor
// with S[String trn!], the garbage collector skips the structs, and frees them
// and their fields while the program still holds them.

struct S[A]
  let text: String
  new create(n: U64) => text = recover val "payload-" + n.string() end

class Make[A]
  fun apply(n: U64): S[A!] ref => S[A!](n)

type Held is ((S[String box] ref, U8) | None)

actor Main
  let _held: Array[Held] = Array[Held]
  var _rounds: USize = 0

  new create(env: Env) =>
    S[String trn](0)
    var i: U64 = 0
    while i < 500 do
      let made = Make[String trn](i)
      _held.push((made, U8(1)))
      i = i + 1
    end
    churn()

    // Use the other type first and last in this method, so that the order in
    // which the compiler reaches the types makes no difference.
    S[String trn](0)

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | (let s: S[String box] ref, _) =>
        if s.text == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
