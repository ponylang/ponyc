// Reads.eq takes a Counter ref and writes to it. The body of Same is checked
// with an eq that takes a U8, so its matches must not give Reads.eq a Counter
// tag or a Counter val.

class Counter
  var n: U64 = 42
trait Same
  fun plain(x: (U8 | Counter tag)): Bool =>
    match x | this => true else false end
  fun in_tuple(x: ((U8 | Counter tag), U8)): Bool =>
    match x | (this, _) => true else false end
  fun from_val(x: (U8 | Counter val)): Bool =>
    match x | this => true else false end
  fun eq(that: U8): Bool
class Reads is Same
  let _out: OutStream
  new create(out: OutStream) => _out = out
  fun eq(that: (U8 | Counter ref)): Bool =>
    match that
    | let c: Counter ref => c.n = 7; _out.print("wrote " + c.n.string())
    end
    true
actor Main
  new create(env: Env) =>
    let r = Reads(env.out)
    env.out.print(r.plain(Counter).string() + " " + r.plain(U8(1)).string())
    env.out.print(r.in_tuple((Counter, 1)).string() + " "
      + r.in_tuple((U8(1), 1)).string())
    env.out.print(r.from_val(recover Counter end).string() + " "
      + r.from_val(U8(1)).string())
