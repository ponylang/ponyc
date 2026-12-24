use @pony_exitcode[None](code: I32)

// Each class has a method whose own type parameter is bounded by the class's
// type parameter, as the interface's method is. The result or the parameter
// matches the interface only because of that bound.
interface Pick[Q: Any val]
  fun box pick[Z: Q](z: Z): Q

class Give[A: Any val]
  new create() => None
  fun box pick[Z: A](z: Z): Z => z

class Provides[A: Any val] is Pick[A]
  new create() => None
  fun box pick[Z: A](z: Z): Z => z

interface Take[Q: Any val]
  fun box take[Z: Q](z: Z): USize

class Size[A: Stringable val]
  new create() => None
  fun box take[Z: A](z: A): USize => z.string().size()

// Each step of the recursion bounds a type parameter by the one before it.
interface Chain[Q: Any val]
  fun box next[Z: Q](z: Z): Chain[Z] box
  fun box pick[Z: Q](z: Z): Q

class Link[A: Any val]
  new create() => None
  fun box next[Z: A](z: Z): Link[Z] box => Link[Z]
  fun box pick[Z: A](z: Z): Z => z

primitive Generic[B: Any val]
  fun pick(b: B): B =>
    let p: Pick[B] box = Give[B]
    p.pick[B](b)

  fun union(u: (Pick[B] box | Give[B] box), b: B): B =>
    u.pick[B](b)

  fun finds(x: Any box): Bool =>
    match x
    | let p: Pick[B] box => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    var code: I32 = 0

    let give: Pick[String] box = Give[String]
    if give.pick[String]("give") != "give" then code = code + 1 end

    let provides: Pick[U64] box = Provides[U64]
    if provides.pick[U64](42) != 42 then code = code + 2 end

    let take: Take[U64] box = Size[U64]
    if take.take[U64](1234) != 4 then code = code + 4 end

    if Generic[String].pick("generic") != "generic" then code = code + 8 end

    if not Generic[String].finds(Give[String]) then code = code + 16 end
    if Generic[String].finds(Give[U64]) then code = code + 32 end

    let chain: Chain[String] box = Link[String]
    let last = chain.next[String]("a").next[String]("b")
    if last.pick[String]("chain") != "chain" then code = code + 64 end

    if Generic[String].union(Give[String], "union") != "union" then
      code = code + 128
    end

    @pony_exitcode(code)
