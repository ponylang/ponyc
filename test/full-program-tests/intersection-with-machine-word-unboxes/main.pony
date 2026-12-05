// A value whose type is an intersection that holds a machine word is a boxed
// machine word. Each case uses such a value where the machine word itself is
// expected, so the value has to be unboxed.
type Is[A] is (A & Any val)
type Word is U16

class Holder
  var f: U32 = 0

class Id[X]
  fun apply(x: X): X => x

primitive Take
  fun apply(u: U32): U32 => u
  fun back(v: (U32 & Any val)): U32 => v
  fun generic_back[A: Any val](v: (A & Any val)): A => v

actor Receiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be word(u: U64) =>
    _out.print("behaviour " + u.string())

  be tuple(t: (U64, U8)) =>
    _out.print("behaviour tuple " + t._1.string())

actor Main
  new create(env: Env) =>
    let x: (U32 & Any val) = 7

    let local: U32 = x
    env.out.print("local " + local.string())

    env.out.print("param " + Take(x).string())

    let t: (U32, U32) = (x, 1)
    env.out.print("tuple " + t._1.string())

    let h = Holder
    h.f = x
    env.out.print("field " + h.f.string())

    let a = Array[U32]
    a.push(x)
    try env.out.print("array " + a(0)?.string()) end

    let g: U32 = Id[(U32 & Any val)](x)
    env.out.print("generic " + g.string())

    let inferred = Id[(U32 & Any val)](x)
    env.out.print("generic inferred " + inferred.string())

    env.out.print("return " + Take.back(x).string())
    env.out.print("generic return " + Take.generic_back[U32](x).string())

    let branch: U32 = if env.args.size() > 0 then x else 0 end
    env.out.print("branch " + branch.string())

    match x
    | let m: U32 => env.out.print("match " + m.string())
    end

    let alias: Is[U32] = 8
    let from_alias: U32 = alias
    env.out.print("alias " + from_alias.string())

    let member: (Word & Any val) = 9
    let from_member: U16 = member
    env.out.print("alias member " + from_member.string())

    let nested: ((U64 & Any val) & Stringable) = 10
    let from_nested: U64 = nested
    env.out.print("nested " + from_nested.string())

    let fl: (F64 & Any val) = 1.5
    let from_fl: F64 = fl
    env.out.print("float " + from_fl.string())

    let b: (Bool & Any val) = true
    let from_b: Bool = b
    env.out.print("bool " + from_b.string())

    // Sent last, so that these lines print after the ones above.
    let r = Receiver(env.out)
    let sent: (U64 & Any val) = 11
    r.word(sent)
    r.tuple((sent, 1))
