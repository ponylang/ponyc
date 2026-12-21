use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps boxed (Outer val, U64) tuples in an Array[Any val] and boxed
// (Outer ref, Outer ref) tuples in an Array[Any ref]. Each Outer's Inner, and
// the String in the Inner's field, are reached only through the Outer's field.
// The walk of an Any val box traces each Outer as immutable and the walk of an
// Any ref box traces each Outer as mutable, and both of those traces reach the
// Outer's fields. A walk that traced an Outer as opaque would leave its Inner
// to be collected. A lost Inner usually crashes the program when check reads
// it. If the program doesn't crash, the exit code is 2 when an immutable
// walk's Inner is lost, 3 when a mutable walk's Inner is lost, and 4 when both
// are.

class Inner
  let text: String

  new create(n: U64) => text = recover val "payload-" + n.string() end

class Outer
  let inner: Inner

  new create(n: U64) => inner = Inner(n)

actor Main
  let _vals: Array[Any val] = Array[Any val]
  let _refs: Array[Any ref] = Array[Any ref]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 250 do
      let o: Outer val = recover val Outer(i) end
      _vals.push((o, i))
      _refs.push((Outer(i), Outer(i + 1000)))
      i = i + 1
    end
    churn()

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
    var imm_good: USize = 0
    var i: U64 = 0
    for h in _vals.values() do
      match h
      | (let o: Outer val, let n: U64) =>
        if (n == i) and (o.inner.text == ("payload-" + i.string())) then
          imm_good = imm_good + 1
        end
      end
      i = i + 1
    end

    var mut_good: USize = 0
    i = 0
    for h in _refs.values() do
      match h
      | (let a: Outer ref, let b: Outer ref) =>
        if (a.inner.text == ("payload-" + i.string())) and
          (b.inner.text == ("payload-" + (i + 1000).string()))
        then
          mut_good = mut_good + 1
        end
      end
      i = i + 1
    end

    let imm_lost = imm_good != 250
    let mut_lost = mut_good != 250
    @pony_exitcode(
      if imm_lost and mut_lost then 4
      elseif mut_lost then 3
      elseif imm_lost then 2
      else 1
      end)
