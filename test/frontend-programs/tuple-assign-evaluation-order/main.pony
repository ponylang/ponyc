class Box
  var f: U32 = 0

class Holder
  var f: U32
  embed _b: Box = Box
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out
    (f, this.helper().f) = (10, 20)

  fun ref helper(): Box =>
    _out.print("ctor f=" + f.string())
    _b

actor Main
  let _out: OutStream
  embed _b: Box = Box

  new create(env: Env) =>
    _out = env.out

    _out.print("-- rhs then lhs order --")
    (_target("lhs1").f, (_target("lhs2").f, _target("lhs3").f)) =
      (_val("rhs1", 1), (_val("rhs2", 2), _val("rhs3", 3)))

    _out.print("-- earlier target defines local --")
    var x: U32
    (x, _pick("x", x).f) = (10, 20)
    (var w: U32, _pick("w", w).f) = (30, 40)

    _out.print("-- earlier target consumes and later reassigns --")
    var y: String iso = recover String .> append("old") end
    (_steal(consume y).f, y) = (1, recover String .> append("new") end)
    _out.print("after reassign: " + (consume y))

    _out.print("-- earlier target restores consumed local --")
    var z: String trn = recover trn String .> append("first") end
    let taken: String val = consume z
    _out.print("taken: " + taken)
    (z, _peek(z).f) = (recover trn String .> append("restored") end, 2)
    let final_z: String val = consume z
    _out.print("after restore: " + final_z)

    _out.print("-- earlier target initializes constructor field --")
    Holder(_out)

  fun ref _val(label: String, n: U32): U32 =>
    _out.print(label)
    n

  fun ref _target(label: String): Box =>
    _out.print(label)
    _b

  fun ref _pick(label: String, n: U32): Box =>
    _out.print(label + "=" + n.string())
    _b

  fun ref _steal(s: String iso): Box =>
    _out.print("steal: " + (consume s))
    _b

  fun ref _peek(s: String box): Box =>
    _out.print("peek: " + s.clone())
    _b
