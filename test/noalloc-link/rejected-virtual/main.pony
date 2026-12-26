// These calls go through the vtable. Here, only the implementer that allocates
// gets an error, not the caller.
trait val Maker
  fun \noalloc\ made(n: USize): USize

class val Maker1 is Maker
  fun \noalloc\ made(n: USize): USize => n

class val Maker2 is Maker
  fun \noalloc\ made(n: USize): USize => n + 1

class val Maker3 is Maker
  fun \noalloc\ made(n: USize): USize => n + 2

class val Maker4 is Maker
  fun \noalloc\ made(n: USize): USize => n + 3

class val Allocator is Maker
  fun \noalloc\ made(n: USize): USize =>
    Array[U8].init(0, n).size()

// One of these implements the methods as behaviours, so a call can send a
// message.
trait tag Notified
  fun \noalloc\ tag notify()
  fun \noalloc\ tag put(s: String)

primitive Notified1 is Notified
  fun \noalloc\ tag notify() => None
  fun \noalloc\ tag put(s: String) => None

primitive Notified2 is Notified
  fun \noalloc\ tag notify() => None
  fun \noalloc\ tag put(s: String) => None

primitive Notified3 is Notified
  fun \noalloc\ tag notify() => None
  fun \noalloc\ tag put(s: String) => None

primitive Notified4 is Notified
  fun \noalloc\ tag notify() => None
  fun \noalloc\ tag put(s: String) => None

actor Sender is Notified
  be \noalloc\ notify() => None

  // A call through Notified reaches a wrapper for this one.
  be \noalloc\ put(s: String) => None

// Its methods don't have \noalloc\, so only a helper can call them.
interface val Plain
  fun plain(n: USize): USize

class val Plain1 is Plain
  fun plain(n: USize): USize => n

class val Plain2 is Plain
  fun plain(n: USize): USize => n + 1

class val Plain3 is Plain
  fun plain(n: USize): USize => n + 2

class val Plain4 is Plain
  fun plain(n: USize): USize => n + 3

class val Plain5 is Plain
  fun plain(n: USize): USize => Array[U8].init(0, n).size()

// Face[String iso] and Face[String iso^] are two types. reach_first names the
// first, but only the second has subtypes here, a Face1 and a Face2. The call
// through Face is a direct call to each of them, and the error is about what
// they do.
class val Wrap[X: #any*]

interface val Face[X: #any*]
  fun face(): USize
  fun g(): (Wrap[X] | None)

primitive Face1[X: #any*]
  fun face(): USize => Keep(Array[U8].init(0, 100))
  fun g(): (Wrap[X] | None) => None

primitive Face2[X: #any*]
  fun face(): USize => Keep(Array[U8].init(0, 200))
  fun g(): (Wrap[X] | None) => None

// The same with a trait that they list through another trait.
trait val TraitFace[X: #any*]
  fun trait_face(): USize
  fun h(): (Wrap[X] | None)

trait val SubTraitFace[X: #any*] is TraitFace[X]

primitive TraitFace1[X: #any*] is SubTraitFace[X]
  fun trait_face(): USize => Keep(Array[U8].init(0, 100))
  fun h(): (Wrap[X] | None) => None

primitive TraitFace2[X: #any*] is SubTraitFace[X]
  fun trait_face(): USize => Keep(Array[U8].init(0, 200))
  fun h(): (Wrap[X] | None) => None

// The same with an intersection.

interface val HiddenA[X: #any*]
  fun hidden(x: U8, y: (U8 | None)): USize
  fun g(): (Wrap[X] | None)

interface val HiddenB
  fun hidden(x: (U8 | None), y: U8): USize

primitive Hidden1[X: #any*]
  fun hidden(x: (U8 | None), y: (U8 | None)): USize =>
    Keep(Array[U8].init(0, 100))
  fun g(): (Wrap[X] | None) => None

primitive Hidden2[X: #any*]
  fun hidden(x: (U8 | None), y: (U8 | None)): USize =>
    Keep(Array[U8].init(0, 200))
  fun g(): (Wrap[X] | None) => None

primitive Keep
  fun \noinline\ apply(a: Array[U8]): USize => a.size()

primitive Callers
  fun \noalloc\ call_made(m: Maker, n: USize): USize =>
    m.made(n)

  fun \noalloc\ call_notify(n: Notified) =>
    n.notify()

  fun \noalloc\ call_put(n: Notified) =>
    n.put("")

  fun \noalloc\ call_plain(p: Plain, n: USize): USize =>
    _plain(p, n)

  fun _plain(p: Plain, n: USize): USize =>
    p.plain(n)

  fun reach_first(
    x: (Face[String iso] | None),
    y: ((HiddenA[String iso] & HiddenB) | None),
    z: (TraitFace[String iso] | None))
  =>
    None

  fun \noalloc\ call_face(n: USize): USize =>
    _face(n)

  fun _face(n: USize): USize =>
    let f: Face[String iso^] =
      if n > 3 then Face1[String iso^] else Face2[String iso^] end
    f.face()

  fun \noalloc\ call_trait_face(n: USize): USize =>
    _trait_face(n)

  fun _trait_face(n: USize): USize =>
    let f: TraitFace[String iso^] =
      if n > 3 then TraitFace1[String iso^] else TraitFace2[String iso^] end
    f.trait_face()

  fun \noalloc\ call_hidden(n: USize): USize =>
    _hidden(n)

  fun _hidden(n: USize): USize =>
    let h: (HiddenA[String iso^] & HiddenB) =
      if n > 3 then Hidden1[String iso^] else Hidden2[String iso^] end
    h.hidden(1, 2)

actor Main
  new create(env: Env) =>
    let n = env.args.size() + 2
    let makers: Array[Maker] = [Maker1; Maker2; Maker3; Maker4; Allocator]
    for maker in makers.values() do
      env.out.print(Callers.call_made(maker, n).string())
    end
    let all: Array[Notified] =
      [Notified1; Notified2; Notified3; Notified4; Sender]
    for notified in all.values() do
      Callers.call_notify(notified)
      Callers.call_put(notified)
    end
    let plains: Array[Plain] = [Plain1; Plain2; Plain3; Plain4; Plain5]
    for plain in plains.values() do
      env.out.print(Callers.call_plain(plain, n).string())
    end
    Callers.reach_first(None, None, None)
    // These calls give the primitives the methods.
    env.out.print(
      (Face1[String iso^].face() + Face2[String iso^].face()).string())
    env.out.print((TraitFace1[String iso^].trait_face() +
      TraitFace2[String iso^].trait_face()).string())
    env.out.print(Callers.call_face(n).string())
    env.out.print(Callers.call_trait_face(n).string())
    env.out.print(Callers.call_hidden(n).string())
