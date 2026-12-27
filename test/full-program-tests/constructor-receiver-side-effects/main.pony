// A constructor call, or a Platform call, on an expression runs that
// expression for its side effects. A receiver that only names something, such
// as a field in its own initialiser, isn't read.
use "collections"

class C
  new create() => None

class D
  new create(x: U8 = 0) => None

struct S
  new create() => None

primitive P
  new create() => None

actor A
  new create() => None

primitive Make
  fun apply(out: OutStream): C =>
    out.print("Make ran")
    C

class Holder
  // The receivers name the fields being initialised, for their type only.
  let map: Map[String, U8] = map.create()
  var list: Array[U8] = list.create()
  embed set: Set[U8] = set.create()

class Embedder
  embed c: C

  new create(out: OutStream) =>
    c = (out.print("embed constructor"); C).create()

class Box2
  new create() => None

interface HasC
  fun box c(): this->Made ref

class Made
  let s: String
  new create() => s = "made"
  new other() => s = "other"

class Source
  let _made: Made = Made.other()
  let _out: OutStream

  new create(out: OutStream) => _out = out

  fun box c(): this->Made ref =>
    _out.print("receiver through a viewpoint")
    _made

actor Main
  new create(env: Env) =>
    (env.out.print("class constructor"); C).create()
    (env.out.print("constructor with an argument"); D).create(3)
    (env.out.print("primitive constructor"); P).create()
    (env.out.print("actor constructor"); A).create()
    (env.out.print("Pointer.create"); Pointer[U8]).create()
    (env.out.print("NullablePointer.none"); NullablePointer[S].none()).none()
    (env.out.print("Platform call"); Platform).linux()
    Make(env.out).create()
    Embedder(env.out)
    let holder = Holder
    (env.out.print("field of a receiver"); holder).map.create()
    env.out.print((holder.map.size() + holder.list.size() + holder.set.size())
      .string())

    // A receiver that names a local in its own declaration is also used only
    // for its type.
    let local: Map[String, U8] ref = local.create()
    var local_var: Array[U8] ref = local_var.create()
    env.out.print((local.size() + local_var.size()).string())

    // The receiver's assignment must happen, or the second consume would give
    // away the object the first one already gave away.
    var x: String iso = recover String end
    let a: String iso = consume x
    (x = recover String end; Box2).create()
    let v: String val = consume a
    let b: String iso = consume x
    env.out.print("same=" + (v is b).string())

    // In `made`, the receiver of `create` is a `(Made ref | Made val)`.
    env.out.print(made[(Source ref | Source val)](Source(env.out)))

  fun made[T: HasC #read](x: T): String =>
    x.c().create().s
