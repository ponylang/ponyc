use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Turn[U8, B iso^] and Turn[U8, B iso] differ only inside the alias's use of
// itself, where one has a B iso and the other a B iso!. The GC keeps what an
// iso reaches and not what an iso! does, so arrays of the two need their own
// trace functions. If an array of the first is traced as an array of the
// second, the GC frees the text of each B, and the Strings that churn
// allocates reuse that memory.

type Turn[X: #any*, Y: #any*] is (None | X! | Array[Turn[Y, X]])

class B
  let text: String

  new iso create(n: USize) =>
    text = recover val "payload-" + n.string() end

actor Main
  let _aliased: Array[Turn[U8, B iso]] = Array[Turn[U8, B iso]]
  let _held: Array[Array[Turn[U8, B iso^]]] = Array[Array[Turn[U8, B iso^]]]

  new create(env: Env) =>
    var i: USize = 0
    while i < 500 do
      let inner = Array[Turn[B iso^, U8]]
      inner.push(B(i))
      let a = Array[Turn[U8, B iso^]]
      a.push(inner)
      _held.push(a)
      i = i + 1
    end
    churn(5)

  be churn(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    if n > 0 then churn(n - 1) else check() end

  be check() =>
    var good: USize = 0
    var i: USize = 0
    for a in _held.values() do
      try
        match a.pop()?
        | let inner: Array[Turn[B iso^, U8]] =>
          match inner.pop()?
          | let b: B iso =>
            if b.text == ("payload-" + i.string()) then good = good + 1 end
          end
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
