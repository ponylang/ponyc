// S[(X iso | Y iso)] and S[(Y iso | X iso)] are the same type with descriptors
// of their own. The program also uses S[(Y iso^ | X iso^)], which is another
// type. The Main actor's GC must find the struct in _held by either of the
// first two descriptors. If it doesn't, it frees the String in it, and the
// Strings that churn allocates reuse the memory.
class X
class Y

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct S[A: #any*]
  var s: String ref = String .> append(Exp())

actor Main
  var _held: ((S[(X iso | Y iso)] ref, U32) | None) = None
  let _env: Env

  new create(env: Env) =>
    _env = env
    let s: (S[(Y iso | X iso)] ref, U32) = (S[(Y iso | X iso)], 7)
    _held = s
    env.out.print(Array[S[(Y iso^ | X iso^)]].size().string())
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 200 then
      churn(n + 1)
    else
      match _held
      | (let s: S[(X iso | Y iso)] ref, _) =>
        _env.out.print(if s.s == Exp() then "kept" else "freed" end)
      else
        _env.out.print("no match")
      end
    end
