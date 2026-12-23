// `W[(A | B)]` and `W[(B | A)]` are one type written two ways. A behavior's
// tuple parameter names the union, and a message sent as either type reaches
// both actors.
class val A
class val B

interface tag Show
  be show(out: OutStream, next: (Show | None))

actor W[X: Any val]
  let _name: String
  embed _log: Array[String] = _log.create()

  new create(name: String) => _name = name

  be f(p: (X, U8)) =>
    _log.push(
      match p
      | (let a: A, let n: U8) => "A " + n.string()
      | (let b: B, let n: U8) => "B " + n.string()
      else
        "wrong"
      end)

  be g(p: (X, (X | None)), n: U8) =>
    _log.push(
      match p
      | (let a: A, let b: B) => "A B " + n.string()
      | (let b: B, let a: A) => "B A " + n.string()
      | (let b: B, None) => "B None " + n.string()
      else
        "wrong"
      end)

  be show(out: OutStream, next: (Show | None)) =>
    for line in _log.values() do out.print(_name + ": " + line) end

    match next
    | let s: Show => s.show(out, None)
    end

interface tag TakesA
  be f(p: (A, U8))

actor Main
  new create(env: Env) =>
    let w1 = W[(A | B)]("w1")
    let w2 = W[(B | A)]("w2")

    for w in [as Any tag: w1; w2].values() do
      match w
      | let x: W[(B | A)] =>
        x.f((A, 1))
        x.g((A, B), 2)
        x.g((B, None), 3)
      end

      match w
      | let x: W[(A | B)] =>
        x.f((B, 4))
        x.g((B, A), 5)
      end

      match w
      | let x: TakesA => x.f((A, 6))
      end
    end

    w1.show(env.out, w2)
