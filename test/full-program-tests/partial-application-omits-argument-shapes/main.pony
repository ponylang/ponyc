// The calls of a partial application's lambda omit different arguments, and the
// method that runs gets each written argument in its place. The defaults of the
// traits are 1, and the classes have others.

trait _T
  fun f(a: U32 = 1, b: U32 = 1, c: U32 = 1, d: U32 = 1): U32
  fun part(a: U32, b: U32 = 1): U32 ?
  fun wide(a: (U32 | None), b: (U32, U8) = (1, 1), c: U32 = 1): U32

class _C is _T
  new create() => None

  fun f(a: U32 = 5, b: U32 = 6, c: U32 = 7, d: U32 = 8): U32 =>
    (a * 1000) + (b * 100) + (c * 10) + d

  fun part(a: U32, b: U32 = 2): U32 ? =>
    if a == 0 then error end
    (a * 10) + b

  fun wide(a: (U32 | None), b: (U32, U8) = (2, 3), c: U32 = 4): U32 =>
    let a' = match a | let n: U32 => n | None => 9 end
    (a' * 1000) + (b._1 * 100) + (b._2.u32() * 10) + c

interface _All
  fun box apply(a: U32 = 0, b: U32 = 0, c: U32 = 0, d: U32 = 0): U32

// The result is boxed.
interface _Last
  fun box apply(a: U32, b: U32, c: U32 = 0, d: U32 = 0): (U32 | None)

interface _Boxed
  fun box apply(a: (U32 | None), b: (U32, U8) = (0, 0), c: U32 = 0)
    : (U32 | None)

interface val _Make
  new val create(a: U32 = 1, b: U32 = 1)
  fun sum(): U32

class val _Made is _Make
  let _sum: U32
  new val create(a: U32 = 2, b: U32 = 3) => _sum = (a * 10) + b
  fun sum(): U32 => _sum

trait val _Bare
  new val create()
  fun @g(a: U32, b: U32 = 1, c: U32 = 1): U32

primitive _BareA is _Bare
  fun @g(a: U32, b: U32 = 2, c: U32 = 3): U32 => (a * 100) + (b * 10) + c

primitive _BareB is _Bare
  fun @g(a: U32, b: U32 = 4, c: U32 = 5): U32 => (a * 100) + (b * 10) + c

primitive _Spec
  fun @bare[A: Any val](a: U32, b: U32 = 1): U32 => (a * 10) + b
  fun @bare[A: Any val](a: U32, b: U32 = 2): U32 iftype A <: U8 => (a * 10) + b
  fun f[A: Any val](a: U32, b: U32 = 3): U32 => (a * 10) + b
  fun f[A: Any val](a: U32, b: U32 = 4): U32 iftype A <: U8 => (a * 10) + b

primitive _Generic
  fun make[A: _Make](): String =>
    let m = A~create()
    m().sum().string() + " " + m(5).sum().string() + " "
      + m(where b = 7).sum().string()

  fun bare[A: _Bare](a: A): String =>
    let g = a~g()
    g(1).string() + " " + g(1 where c = 9).string()

  fun spec[A: Any val](): String =>
    let s = _Spec~bare[A]()
    let f = _Spec~f[A]()
    s(1).string() + " " + f(1).string()

  // The lambda is outside the iftype. There, `needs` has no default argument,
  // and None doesn't fit its parameter.
  fun inside[A: _Needs #read](x: A): String =>
    iftype A <: _Omits #read then (x~needs())().string() else "" end

  // The lambda is outside the iftype.
  fun narrowed[A: Any val](x: _T): String =>
    iftype A <: U8 then (x~f())().string() else (x~f(0))().string() end

interface _Needs
  fun needs(x: U8): U32

interface _Omits
  fun needs(x: (U8 | None) = None): U32

class _Both
  new create() => None
  fun needs(x: (U8 | None) = 9): U32 =>
    match x | let n: U8 => n.u32() else 0 end

interface tag _Sends
  be send(out: OutStream, a: U32, b: U32 = 1)

actor _Actor
  be send(out: OutStream, a: U32, b: U32 = 2) =>
    out.print("behavior " + a.string() + " " + b.string())

class _Counter
  var n: U32 = 4

  fun ref next(a: U32, b: U32 = 1): U32 =>
    n = n + 1
    (n * 100) + (a * 10) + b

primitive _Where
  fun line(x: U32, loc: SourceLoc = __loc, y: U32 = 8): String =>
    loc.line().string() + " " + y.string()

actor Main
  new create(env: Env) =>
    let out = env.out
    let t: _T = _C
    let l = t~f()
    out.print("direct " + l().string() + " " + l(0).string() + " "
      + l(where b = 0).string() + " " + l(where c = 0).string() + " "
      + l(where d = 0).string() + " " + l(0 where d = 0).string() + " "
      + l(where b = 0, d = 0).string() + " " + l(0, 0, 0).string())

    let bound = t~f(where b = 0)
    out.print("bound " + bound().string() + " " + bound(9).string() + " "
      + bound(where c = 9).string() + " " + bound(where d = 9).string())

    let all: _All = l
    let last: _Last = l
    out.print("interfaces " + all().string() + " " + all(0).string() + " "
      + all(where b = 0).string() + " " + all(0 where d = 0).string() + " "
      + last(0, 0).string() + " " + last(0, 0 where d = 0).string() + " "
      + last(1, 2, 3, 4).string())

    // A lambda that calls a lambda, and one that calls that one.
    let n = l~apply()
    let nn = n~apply(0)
    out.print("nested " + n().string() + " " + n(where b = 0).string() + " "
      + nn().string() + " " + nn(where d = 0).string())

    let p = t~part()
    out.print("partial " + try p(3)?.string() else "error" end + " "
      + try p(0)?.string() else "error" end + " "
      + try p(3, 4)?.string() else "error" end)

    let w = t~wide()
    let boxed: _Boxed = w
    out.print("wide " + w(1).string() + " " + w(None).string() + " "
      + w(1, (5, 6)).string() + " " + w(1 where c = 0).string() + " "
      + boxed(1).string() + " " + boxed(None, (5, 6)).string())

    out.print("constructor " + _Generic.make[_Made]())
    out.print("bare " + _Generic.bare[_BareA](_BareA) + " "
      + _Generic.bare[_BareB](_BareB))
    out.print("specialization " + _Generic.spec[U8]() + " "
      + _Generic.spec[U16]())
    out.print("iftype " + _Generic.narrowed[U8](t) + " "
      + _Generic.narrowed[U16](t) + " " + _Generic.inside[_Both](_Both))

    let c: _Counter = _Counter
    let next = c~next()
    out.print("state " + next(0).string() + " " + next(0).string() + " "
      + c.n.string())

    // `__loc` is the line of the call of the lambda.
    let where' = _Where~line(1)
    out.print("location "
      + where'())

    let s: _Sends = _Actor
    (s~send(out))(1)
