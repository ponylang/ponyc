// A behavior or an actor's constructor that is called through a trait, a union
// or a type parameter with an omitted argument sends the default argument of
// the actor's own behavior or constructor. The default is evaluated by the
// sender: it is an iso object that the actor then owns.
use "collections"

class iso _Data
  let name: String
  let values: Array[String] = Array[String]

  new iso create(name': String) =>
    name = name'
    for i in Range[USize].till(0, 3) do values.push(name' + i.string()) end

  fun box string(): String =>
    name + " " + ",".join(values.values())

trait tag _Receiver
  be take(done: _Done, a: U32, d: _Data iso = _Data("trait"))

trait tag _Made
  new tag create(done: _Done, d: _Data iso = _Data("trait"))

actor _X is _Receiver
  new create() => None
  be take(done: _Done, a: U32, d: _Data iso = _Data("X")) =>
    let d': _Data val = consume d
    done(a, "take " + d'.string())

actor _Y is _Receiver
  new create() => None
  be take(done: _Done, a: U32, d: (_Data iso | None) = None) =>
    done(a, "take " +
      match consume d | let x: _Data val => x.name else "none" end)

// A function can implement the behavior.
primitive _Z is _Receiver
  fun tag take(done: _Done, a: U32, d: _Data iso = _Data("Z")) =>
    let d': _Data val = consume d
    done(a, "fun " + d'.name)

actor _MadeX is _Made
  new create(done: _Done, d: _Data iso = _Data("made X")) =>
    let d': _Data val = consume d
    done(5, d'.string())

actor _Done
  let _env: Env
  let _lines: Array[String] = Array[String].init("", 7)
  var _waiting: USize = 7

  new create(env: Env) => _env = env

  be apply(index: U32, line: String) =>
    try _lines(index.usize())? = line end
    _waiting = _waiting - 1
    if _waiting == 0 then
      for l in _lines.values() do _env.out.print(l) end
    end

primitive _Make[A: _Made tag]
  fun apply(done: _Done) => A.create(done)

actor Main
  new create(env: Env) =>
    let done = _Done(env)
    let x: _Receiver = _X
    x.take(done, 0)
    let y: (_X | _Y) = _Y
    y.take(done, 1)
    let z: _Receiver = _Z
    z.take(done, 2)
    let xy: (_X | _Y) = _X
    xy.take(done, 3)
    y.take(done, 4, _Data("given"))
    _Make[_MadeX](done)
    let same = (x .> take(done, 6)) is x
    if not same then env.exitcode(1) end
