class C
  new iso create() => None
  new iso create_with[T](n: U8) => None

class Holder
  var f: C iso = recover C end

  fun ref reset() =>
    f = (consume f; f.create())
    f = (consume f; this.f.create_with[U8](1))

actor A
  new create() => None

class ActorHolder
  var a: A = A

  fun ref reset() =>
    a = (consume a; a.create())

actor Main
  new create(env: Env) =>
    Holder.reset()
    ActorHolder.reset()
    let fn = {ref ()(x: C iso = recover C end) => x = (consume x; x.create())}
    fn()
