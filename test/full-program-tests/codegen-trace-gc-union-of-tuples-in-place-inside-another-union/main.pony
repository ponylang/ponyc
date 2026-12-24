// Ref is a union of tuples that is stored in place. In (Ref | None) it's a
// boxed tuple, and the box has to be traced by the members of Ref: the None
// beside a C says that code can read the C, although the other tuple holds a C
// as tag. The tuple that Ref is stored as doesn't say that.

class C
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

primitive Garbage
  fun apply() =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String.>append("junk in ").>append(i.string()) end)
      i = i + 1
    end

type Ref is (((U8 | None), C ref) | (U8, C tag))

actor Main
  let _env: Env
  let _direct: Array[(Ref | None)] = _direct.create()
  let _through_ref: Array[(Ref | None)] = _through_ref.create()

  new create(env: Env) =>
    _env = env
    var i: USize = 0
    while i < 500 do
      _direct.push((None, C(i)))
      let r: Ref = (None, C(i))
      _through_ref.push(r)
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    _env.out.print("direct " + count(_direct).string())
    _env.out.print("through Ref " + count(_through_ref).string())

  fun count(all: Array[(Ref | None)] box): USize =>
    var good: USize = 0
    for (i, t) in all.pairs() do
      match t
      | (None, let c: C box) => if c.s == Text(i) then good = good + 1 end
      end
    end
    good
